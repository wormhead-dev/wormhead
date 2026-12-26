// SPDX-License-Identifier: GPL-3.0-or-later
// FIPS 180-4 SHA-256 compression and incremental hasher.
#include <wh/protocol/sha256.hh>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::protocol::sha256 {

namespace {

constexpr std::array<std::uint32_t, 64> ROUND_CONSTANTS{
    0x428A2F98U, 0x71374491U, 0xB5C0FBCFU, 0xE9B5DBA5U, 0x3956C25BU, 0x59F111F1U, 0x923F82A4U, 0xAB1C5ED5U,
    0xD807AA98U, 0x12835B01U, 0x243185BEU, 0x550C7DC3U, 0x72BE5D74U, 0x80DEB1FEU, 0x9BDC06A7U, 0xC19BF174U,
    0xE49B69C1U, 0xEFBE4786U, 0x0FC19DC6U, 0x240CA1CCU, 0x2DE92C6FU, 0x4A7484AAU, 0x5CB0A9DCU, 0x76F988DAU,
    0x983E5152U, 0xA831C66DU, 0xB00327C8U, 0xBF597FC7U, 0xC6E00BF3U, 0xD5A79147U, 0x06CA6351U, 0x14292967U,
    0x27B70A85U, 0x2E1B2138U, 0x4D2C6DFCU, 0x53380D13U, 0x650A7354U, 0x766A0ABBU, 0x81C2C92EU, 0x92722C85U,
    0xA2BFE8A1U, 0xA81A664BU, 0xC24B8B70U, 0xC76C51A3U, 0xD192E819U, 0xD6990624U, 0xF40E3585U, 0x106AA070U,
    0x19A4C116U, 0x1E376C08U, 0x2748774CU, 0x34B0BCB5U, 0x391C0CB3U, 0x4ED8AA4AU, 0x5B9CCA4FU, 0x682E6FF3U,
    0x748F82EEU, 0x78A5636FU, 0x84C87814U, 0x8CC70208U, 0x90BEFFFAU, 0xA4506CEBU, 0xBEF9A3F7U, 0xC67178F2U,
};

constexpr std::uint32_t read_be32(std::span<const std::uint8_t> bytes) {
    return (std::uint32_t{bytes[0]} << 24) | (std::uint32_t{bytes[1]} << 16) | (std::uint32_t{bytes[2]} << 8) |
           std::uint32_t{bytes[3]};
}

constexpr void write_be32(std::span<std::uint8_t, 4> out, std::uint32_t value) {
    out[0] = static_cast<std::uint8_t>(value >> 24);
    out[1] = static_cast<std::uint8_t>(value >> 16);
    out[2] = static_cast<std::uint8_t>(value >> 8);
    out[3] = static_cast<std::uint8_t>(value);
}

constexpr void write_be64(std::span<std::uint8_t, 8> out, std::uint64_t value) {
    write_be32(out.first<4>(), static_cast<std::uint32_t>(value >> 32));
    write_be32(out.last<4>(), static_cast<std::uint32_t>(value));
}

}  // namespace

void Hasher::compress(std::span<const std::uint8_t, BLOCK_SIZE> block) {
    std::array<std::uint32_t, 64> schedule{};
    for (std::size_t index = 0; index < 16; ++index) {
        schedule.at(index) = read_be32(block.subspan(index * 4, 4));
    }

    for (std::size_t index = 16; index < schedule.size(); ++index) {
        const std::uint32_t w15 = schedule.at(index - 15);
        const std::uint32_t w2 = schedule.at(index - 2);
        const std::uint32_t s0 = std::rotr(w15, 7) ^ std::rotr(w15, 18) ^ (w15 >> 3);
        const std::uint32_t s1 = std::rotr(w2, 17) ^ std::rotr(w2, 19) ^ (w2 >> 10);
        schedule.at(index) = schedule.at(index - 16) + s0 + schedule.at(index - 7) + s1;
    }

    auto [a, b, c, d, e, f, g, h] = state_;
    for (std::size_t index = 0; index < 64; ++index) {
        const std::uint32_t big_s1 = std::rotr(e, 6) ^ std::rotr(e, 11) ^ std::rotr(e, 25);
        const std::uint32_t choose = (e & f) ^ (~e & g);
        const std::uint32_t temp1 = h + big_s1 + choose + ROUND_CONSTANTS.at(index) + schedule.at(index);
        const std::uint32_t big_s0 = std::rotr(a, 2) ^ std::rotr(a, 13) ^ std::rotr(a, 22);
        const std::uint32_t majority = (a & b) ^ (a & c) ^ (b & c);
        const std::uint32_t temp2 = big_s0 + majority;

        h = g;
        g = f;
        f = e;
        e = d + temp1;
        d = c;
        c = b;
        b = a;
        a = temp1 + temp2;
    }

    state_[0] += a;
    state_[1] += b;
    state_[2] += c;
    state_[3] += d;
    state_[4] += e;
    state_[5] += f;
    state_[6] += g;
    state_[7] += h;
}

void Hasher::update(std::span<const std::uint8_t> data) {
    total_bytes_ += data.size();

    while (!data.empty()) {
        const std::size_t take = std::min(BLOCK_SIZE - buffered_, data.size());
        std::copy_n(data.begin(), take, buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_));
        buffered_ += take;
        data = data.subspan(take);

        if (buffered_ == BLOCK_SIZE) {
            compress(buffer_);
            buffered_ = 0;
        }
    }
}

Digest Hasher::finish() {
    constexpr std::size_t LENGTH_BYTES = 8;
    constexpr std::size_t PAD_LIMIT = BLOCK_SIZE - LENGTH_BYTES;

    const std::uint64_t bit_length = total_bytes_ * 8U;
    buffer_.at(buffered_++) = 0x80U;

    if (buffered_ > PAD_LIMIT) {
        std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_), buffer_.end(), std::uint8_t{0});
        compress(buffer_);
        buffered_ = 0;
    }

    std::fill(buffer_.begin() + static_cast<std::ptrdiff_t>(buffered_),
              buffer_.begin() + static_cast<std::ptrdiff_t>(PAD_LIMIT), std::uint8_t{0});
    write_be64(std::span(buffer_).last<LENGTH_BYTES>(), bit_length);
    compress(buffer_);

    Digest out{};
    for (std::size_t index = 0; index < state_.size(); ++index) {
        write_be32(std::span(out).subspan(index * 4, 4).first<4>(), state_.at(index));
    }

    return out;
}

Digest digest(std::span<const std::uint8_t> data) {
    Hasher hasher;
    hasher.update(data);
    return hasher.finish();
}

bool constant_time_equal(const Digest& left, const Digest& right) {
    std::uint8_t diff = 0;
    for (std::size_t index = 0; index < DIGEST_SIZE; ++index) {
        diff = static_cast<std::uint8_t>(diff | (left.at(index) ^ right.at(index)));
    }

    return diff == 0;
}

}  // namespace wh::protocol::sha256
