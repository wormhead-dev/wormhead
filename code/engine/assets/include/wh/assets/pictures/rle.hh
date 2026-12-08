// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::rle -- the pixel compression of WA.exe 3.8.1's .img and .spr
// files.
//
// The stream is a list of codes, each starting with one byte b:
//   b < 0x80     a literal: one pixel, dictionary[b]
//   b >= 0x80    a copy of earlier output; with n = (b >> 3) & 15 and
//                d = (b & 7) << 8 | next byte:
//     n != 0     copy n + 2 pixels from d + 1 pixels back (2 bytes)
//     n == 0     copy third byte + 18 pixels from d pixels back (3 bytes);
//                the long form counts the distance one shorter than the
//                short form, as WA.exe does
//     n == d == 0  the end (2 bytes)
// Copies run forward a byte at a time, so they may overlap their own output.
// Literals go through the dictionary; copies do not. WA.exe decodes without
// any bound; this decoder stops with an error where WA.exe would read or
// write outside its buffers.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets::rle {

using Dictionary = std::array<std::uint8_t, 256>;

enum class DecodeFailure : std::uint8_t {
    TRUNCATED,               // a code runs past the end of the stream, or there is no end code
    REFERENCE_BEFORE_START,  // a copy reaches before the first pixel
    OUTPUT_OVERFLOW,         // the pixels do not fit the caller's capacity
};

struct Decoded {
    std::vector<std::uint8_t> pixels;
    std::size_t stream_size = 0;  // bytes of the stream up to and including the end code
};

// Decodes `stream` with `dictionary`, producing at most `capacity` pixels.
[[nodiscard]] std::expected<Decoded, DecodeFailure> decode(std::span<const std::uint8_t> stream,
                                                           const Dictionary& dictionary, std::size_t capacity);

}  // namespace wh::assets::rle
