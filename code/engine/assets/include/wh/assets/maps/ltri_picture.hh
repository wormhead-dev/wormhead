// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::ltri -- the 1-bit pictures of a drawn map (a .thm of type 1, a
// replay's map block of kind 1) in the "LTRI" format, which WA.exe 3.8.1
// reads through a third-party imaging library. The codec is not WA.exe's
// own; this is the format as it is laid out:
//
//   - a 28-byte header: "LTRI", flags, 1, width, height, ... (WA.exe checks
//     it, read_thm in map.hh);
//   - then an adaptive arithmetic code (the Witten-Neal-Cleary coder with
//     17-bit registers) of fax-like rows: each row is a list of modes, 0 a
//     pair of runs (white then black, or the other way round, each a sum of
//     codes up to 63 or of 64-pixel steps), 1..7 a change three pixels
//     before to three after the row above's next change of the other
//     colour, 8 a pass over the row above's next black span. The mode is
//     coded by the two modes before it (81 models of 9 symbols); the runs
//     by colour (two models of 104 symbols).
//
// A row starts white. The pictures come out top row first, a pixel per
// byte: 1 where the map is land, 0 where it is not, as WA.exe's mono.tmp
// carries them to the drawn map's generator.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets::ltri {

inline constexpr std::size_t HEADER_SIZE = 28;

enum class DecodeFailure : std::uint8_t {
    SHORT_HEADER,   // fewer than the header's 28 bytes
    NOT_LTRI,       // the header does not start "LTRI"
    BAD_SIZE,       // a width or height of 0, or one past the codec's 30000
    TRUNCATED,      // the code ends before the last row does (the codec's own error)
    ROW_OVERFLOW,   // a row's changes past what the codec takes (the game may crash)
    // A row of more than 65,536 codes, where a drawn map's row needs under
    // 6,000: codes that draw nothing let a small file keep the reader busy
    // for minutes. The limit is WORMHEAD's own; the format has none.
    TOO_MANY_CODES,
    // A run of fewer than no pixels (a change before the one before it, or
    // after a change past the row's end): the codec's row writer gets it as
    // it is; what it draws then is not known.
    BACKWARD_RUN,
};

struct Picture {
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::vector<std::uint8_t> pixels;  // width * height, top row first, 1 for land
    std::size_t stream_size = 0;       // the code's bytes read, after the header
};

// Decodes a 1-bit LTRI file starting at its "LTRI" header.
[[nodiscard]] std::expected<Picture, DecodeFailure> decode(std::span<const std::uint8_t> file);

// The 1-bit LTRI file of a picture `width` pixels wide, as many rows high as
// `pixels` holds, any pixel but 0 land: header and code. It takes the sizes
// decode() does: a width and a height from 1 to 29999, and whole rows.
[[nodiscard]] std::vector<std::uint8_t> encode(std::uint16_t width, std::span<const std::uint8_t> pixels);

}  // namespace wh::assets::ltri
