// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::bmp -- the BMP files of WA.exe 3.8.1's front end (WA\graphics),
// through either of its two readers, and the palette remap one of them can
// apply.
//
// WINDOWS: LoadImageA(LR_LOADFROMFILE | LR_CREATEDIBSECTION) and GetObjectA,
// as the game reads fonts, frame sheets, strips, picture controls and
// buttons. WA.exe only checks for 8 bits per pixel; the rest is Windows'
// decoding, narrowed here to what every retail file uses: a 40, 108 or
// 124-byte header, one plane, uncompressed, bottom-up. Windows copies the
// pixels into the DIB section through their colours, so each pixel becomes
// the first colour-table entry of its colour (red, green and blue; the
// fourth byte does not count): a table with a colour twice gives the
// second's pixels the first's index.
//
// WA: WA.exe's own decoder, as the game uses it for its sprite pictures,
// asking for 8 bits: 1, 4 and 8-bit files, raw or run-length encoded, the
// colour table always read from file offset 54. It checks no bounds; what
// would make it read or write outside its buffers is a named error here.
//
// Either way the pixels are palette indices: the screen palette (a .pal,
// see palette_file.hh) decides their colours, unless a remap is asked for.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <vector>

namespace wh::assets {

inline constexpr std::size_t BMP_PALETTE_SIZE = 256;
// This library's limit on a picture WA's reader decodes (16 M pixels): the
// front end runs at 640 x 480, and the decoders index pixels in size_t.
inline constexpr std::uint64_t MAX_BMP_PIXELS = 0x1000000;

// The info header's compression (biCompression). WA's reader decodes a 4 or
// 8-bit file of any value but UNCOMPRESSED as run-length encoded, by its depth.
enum class BmpCompression : std::uint32_t {
    UNCOMPRESSED = 0,
    RLE8 = 1,
    RLE4 = 2,
};

enum class BmpReader : std::uint8_t {
    WINDOWS,
    WA,
};

enum class BmpError : std::uint8_t {
    NOT_BMP,                  // no "BM"
    TRUNCATED_HEADER,         // under 54 bytes, or the colour table runs past the file
    UNSUPPORTED_HEADER,       // WA: an info header under 40 bytes; WINDOWS: not 40, 108 or 124, or not one plane
    NOT_8_BIT,                // WINDOWS: the game refuses it (a button would copy garbage)
    NOT_PALETTED,             // WA: 24 or 32 bits, with 8 asked for (gfx error 0x82B)
    UNSUPPORTED_BIT_DEPTH,    // WA: not 1, 4, 8, 24 or 32 bits
    UNSUPPORTED_COMPRESSION,  // WINDOWS: compressed (Windows' own decoding is not verified)
    TOP_DOWN_UNSUPPORTED,     // a negative height: WA.exe's row order (or allocation) for it is not settled
    EMPTY_IMAGE,              // no width or no height
    TOO_MANY_COLOURS,         // over 256 (WA's reader overflows its 1024-byte table)
    TRUNCATED_PIXELS,         // the pixels run past the file
    RLE_RUN_PAST_ROW,         // WA: a run or literal past the row (WA.exe writes on into the next row)
    UNWRITTEN_PIXELS,         // WA: the run-length data leaves pixels unset (the game shows unset pixels there)
    PIXEL_PAST_COLOUR_TABLE,  // WINDOWS: a pixel past a short table (what Windows maps it to is not settled)
    TOO_LARGE,                // WA: over max_bmp_pixels (this library's limit)
};

struct BmpPicture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::uint16_t source_bits = 0;     // the file's depth: 1, 4 or 8
    std::vector<std::uint8_t> pixels;  // width per row, top row first, indices as the reader leaves them
    // The file's colour table (biClrUsed entries, or 1 << bits). WINDOWS
    // reads it after the info header, WA always at offset 54.
    std::vector<Rgb> colour_table;
    bool colour_table_at_54 = false;     // WA with an info header longer than 40 bytes
    bool compression_read_as_rle = false;  // WA: an 8-bit file of compression 3 or more decodes as RLE8
    bool rle_delta_ends_picture = false;   // WA: the "delta" code stops the decoding
    std::size_t trailing_bytes = 0;        // after the pixels (uncompressed files)
};

[[nodiscard]] std::expected<BmpPicture, BmpError> read_bmp(std::span<const std::uint8_t> file, BmpReader reader);

// The game's remap of a WA-read picture to a screen palette:
// nothing when the identity test passes (every one of the 256 entries
// matches the target), else for each table entry the first target entry with
// the smallest trunc(|dR| + 1.2f |dG| + 0.8f |dB|) (the constants are floats
// widened to doubles). A table shorter than 256 never passes the identity
// test in this model: WA.exe compares the entries past it, which are unset.
[[nodiscard]] std::optional<std::array<std::uint8_t, BMP_PALETTE_SIZE>> remap_table(
    std::span<const Rgb> colour_table, std::span<const Rgb, BMP_PALETTE_SIZE> target);

enum class RemapError : std::uint8_t {
    UNINITIALISED_COLOUR_USED,  // a pixel past the colour table: the game shows it in an unset colour
};

// The picture's pixels as the remap leaves them with a palette.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, RemapError> remap_pixels(
    const BmpPicture& picture, std::span<const Rgb, BMP_PALETTE_SIZE> target);

}  // namespace wh::assets
