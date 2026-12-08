// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/rows.hh>

#include <cassert>
#include <cstddef>
#include <cstring>

namespace wh::renderer {

namespace {

constexpr std::size_t CHUNK = sizeof(std::uint64_t);
constexpr std::uint64_t LOW_BITS = 0x0101010101010101ULL;
constexpr std::uint64_t HIGH_BITS = 0x8080808080808080ULL;

// Some byte of the word is zero (the exact borrow test).
bool has_zero_byte(std::uint64_t word) { return ((word - LOW_BITS) & ~word & HIGH_BITS) != 0; }

void key_bytes(std::span<const std::uint8_t> source, std::span<std::uint8_t> target) {
    for (std::size_t at = 0; at < source.size(); ++at) {
        if (source[at] != 0) {
            target[at] = source[at];
        }
    }
}

}  // namespace

void key_row(std::span<const std::uint8_t> source, std::span<std::uint8_t> target) {
    assert(source.size() == target.size());
    std::size_t at = 0;
    for (; at + CHUNK <= source.size(); at += CHUNK) {
        std::uint64_t word = 0;
        std::memcpy(&word, source.subspan(at, CHUNK).data(), CHUNK);

        if (word == 0) {
            continue;
        }

        if (has_zero_byte(word)) {
            key_bytes(source.subspan(at, CHUNK), target.subspan(at, CHUNK));
        } else {
            std::memcpy(target.subspan(at, CHUNK).data(), &word, CHUNK);
        }
    }

    key_bytes(source.subspan(at), target.subspan(at));
}

}  // namespace wh::renderer
