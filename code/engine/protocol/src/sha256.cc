// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/protocol/sha256.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::protocol {

namespace {

// The first 32 bits of the fractional parts of the cube roots of the first
// 64 primes (FIPS 180-4 4.2.2).
constexpr std::array<std::uint32_t, 64> ROUND_CONSTANTS{
    0x428A2F98, 0x71374491, 0xB5C0FBCF, 0xE9B5DBA5, 0x3956C25B, 0x59F111F1, 0x923F82A4, 0xAB1C5ED5,
    0xD807AA98, 0x12835B01, 0x243185BE, 0x550C7DC3, 0x72BE5D74, 0x80DEB1FE, 0x9BDC06A7, 0xC19BF174,
    0xE49B69C1, 0xEFBE4786, 0x0FC19DC6, 0x240CA1CC, 0x2DE92C6F, 0x4A7484AA, 0x5CB0A9DC, 0x76F988DA,
    0x983E5152, 0xA831C66D, 0xB00327C8, 0xBF597FC7, 0xC6E00BF3, 0xD5A79147, 0x06CA6351, 0x14292967,
    0x27B70A85, 0x2E1B2138, 0x4D2C6DFC, 0x53380D13, 0x650A7354, 0x766A0ABB, 0x81C2C92E, 0x92722C85,
    0xA2BFE8A1, 0xA81A664B, 0xC24B8B70, 0xC76C51A3, 0xD192E819, 0xD6990624, 0xF40E3585, 0x106AA070,
    0x19A4C116, 0x1E376C08, 0x2748774C, 0x34B0BCB5, 0x391C0CB3, 0x4ED8AA4A, 0x5B9CCA4F, 0x682E6FF3,
    0x748F82EE, 0x78A5636F, 0x84C87814, 0x8CC70208, 0x90BEFFFA, 0xA4506CEB, 0xBEF9A3F7, 0xC67178F2,
};

// The first 32 bits of the fractional parts of the square roots of the first
// 8 primes (5.3.3).
constexpr std::array<std::uint32_t, 8> INITIAL_HASH{0x6A09E667, 0xBB67AE85, 0x3C6EF372, 0xA54FF53A,
                                                    0x510E527F, 0x9B05688C, 0x1F83D9AB, 0x5BE0CD19};

constexpr std::size_t BLOCK_BYTES = 64;
constexpr std::size_t SCHEDULE_WORDS = 64;
constexpr std::size_t BLOCK_WORDS = 16;
// The padding: a one bit after the message, then zeros, then the message's
// length in bits as a big-endian 64-bit number (5.1.1).
constexpr std::uint8_t END_BIT = 0x80;
constexpr std::size_t LENGTH_BYTES = 8;

using Hash = std::array<std::uint32_t, INITIAL_HASH.size()>;

std::uint32_t big_endian_word(std::span<const std::uint8_t> bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

// One block into the hash (6.2.2).
void compress(Hash& hash, std::span<const std::uint8_t, BLOCK_BYTES> block) {
    std::array<std::uint32_t, SCHEDULE_WORDS> schedule{};

    for (std::size_t word = 0; word < BLOCK_WORDS; ++word) {
        schedule[word] = big_endian_word(block.subspan(4 * word, 4));
    }

    for (std::size_t word = BLOCK_WORDS; word < SCHEDULE_WORDS; ++word) {
        const std::uint32_t early = schedule[word - 15];
        const std::uint32_t late = schedule[word - 2];
        const std::uint32_t sigma0 = std::rotr(early, 7) ^ std::rotr(early, 18) ^ (early >> 3);
        const std::uint32_t sigma1 = std::rotr(late, 17) ^ std::rotr(late, 19) ^ (late >> 10);
        schedule[word] = schedule[word - 16] + sigma0 + schedule[word - 7] + sigma1;
    }

    Hash work = hash;

    for (std::size_t round = 0; round < SCHEDULE_WORDS; ++round) {
        const auto [a, b, c, d, e, f, g, h] = work;
        const std::uint32_t sum1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t choice = (e & f) ^ (~e & g);
        const std::uint32_t first = h + sum1 + choice + ROUND_CONSTANTS[round] + schedule[round];
        const std::uint32_t sum0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        work = {first + sum0 + majority, a, b, c, d + first, e, f, g};
    }

    for (std::size_t word = 0; word < hash.size(); ++word) {
        hash[word] += work[word];
    }
}

}  // namespace

Sha256 sha256(std::span<const std::uint8_t> bytes) {
    Hash hash = INITIAL_HASH;
    const std::size_t whole = bytes.size() / BLOCK_BYTES;

    for (std::size_t block = 0; block < whole; ++block) {
        compress(hash, bytes.subspan(block * BLOCK_BYTES).first<BLOCK_BYTES>());
    }

    // The rest and the padding: one block, or two when the length does not
    // fit after the rest.
    const std::span<const std::uint8_t> rest = bytes.subspan(whole * BLOCK_BYTES);
    std::array<std::uint8_t, 2 * BLOCK_BYTES> tail{};
    std::ranges::copy(rest, tail.begin());
    tail[rest.size()] = END_BIT;
    const std::size_t blocks = rest.size() + 1 + LENGTH_BYTES <= BLOCK_BYTES ? 1 : 2;
    const std::uint64_t bits = std::uint64_t{bytes.size()} * 8;

    for (std::size_t byte = 0; byte < LENGTH_BYTES; ++byte) {
        tail[(blocks * BLOCK_BYTES) - 1 - byte] = static_cast<std::uint8_t>(bits >> (8 * byte));
    }

    for (std::size_t block = 0; block < blocks; ++block) {
        compress(hash, std::span<const std::uint8_t>(tail).subspan(block * BLOCK_BYTES).first<BLOCK_BYTES>());
    }

    Sha256 digest{};

    for (std::size_t word = 0; word < hash.size(); ++word) {
        for (std::size_t byte = 0; byte < 4; ++byte) {
            digest[(4 * word) + byte] = static_cast<std::uint8_t>(hash[word] >> (24 - (8 * byte)));
        }
    }

    return digest;
}

}  // namespace wh::protocol
