// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::editor_picture -- the two picture files WA.exe 3.8.1's Map
// editor loads as colour maps besides .png and .cus: an .img and a .dat, a
// land.dat such as the generator writes.
//
// .img, little endian:
//   "IMG\x1A"  u32 length (counted from the file's start)
//   u16 flags: the low byte must be 8; 0x4000 compressed, 0x8000 a palette
//       follows. No description is skipped, unlike the game's reader.
//   [palette] u16 n, n RGB triples
//   u16 width, u16 height, then up to the next multiple of 4 of the file
//   pixels: compressed, the .img rle (rle.hh) up to the length, through a
//       table that keeps 0 and the first 64 colours; otherwise height rows
//       of width bytes.
//   The palette is entry 0 black, then the first 64 colours from entry 1;
//   its count is n + 1 even past 64, the entries past 64 black.
//
// .dat, little endian:
//   "LND\x1A" (or "LND\x1B", whose pixels may be compressed)
//   u32 length  u32 width  u32 height  ...  u32 count at +28, count x 8
//   bytes, then the art: "IMG\x1A"  u32 length  u16 flags  [palette as
//   .img's, all of it]  u16 width  u16 height, which must be the header's.
//   An older "LND\x1A" layout has the count at +20 and the art at
//   +28 + 8 x count, behind one byte more.
//   pixels: "LND\x1A", width x height bytes straight after the size;
//   "LND\x1B", from the next multiple of 4 of the file, compressed when the
//   art's flags have 0x4000 (the .dat rle below).
//
// WA.exe reads both without bounds. Where it would read past the file, crash
// or show wrong pixels, these refuse the file.
#pragma once

#include <wh/assets/pictures/paletted_picture.hh>

#include <cstdint>
#include <expected>
#include <span>

namespace wh::assets {

// The colours of an .img the editor copies; the rest of its palette is 0.
inline constexpr std::uint16_t EDITOR_IMG_COLOURS = 64;
// This library's limit on an editor picture, as on a PNG map's
// (DEFAULT_MAX_MAP_PIXELS in map.hh).
inline constexpr std::uint64_t DEFAULT_MAX_EDITOR_PICTURE_PIXELS = 0x10000000;

enum class EditorPictureError : std::uint8_t {
    // WA.exe's message 1256:
    BAD_MAGIC,              // not "IMG\x1A", or not "LND\x1A" / "LND\x1B"
    UNSUPPORTED_BIT_DEPTH,  // .img: the flags' low byte isn't 8
    SIZE_MISMATCH,          // .dat: the art's size isn't the header's
    MISSING_ART,            // .dat: no "IMG\x1A" where the art starts
    TRUNCATED_PIXELS,       // .dat: fewer pixels than width x height
    BAD_COMPRESSION,        // .dat: the rle stream fails or doesn't fill the picture exactly;
                            // .img: it runs past its bytes or its picture, or back past its start
                            // (WA.exe goes on reading and writing)
    // This library's own, where the game may crash or show wrong pixels:
    TRUNCATED_HEADER,          // a field runs past the file
    // No palette. .img: WA.exe keeps the last map's colours and decodes
    // through a table it never filled. .dat: WA.exe loads it with a count of
    // 2, whose colours aren't known.
    NO_PALETTE,
    PALETTE_TOO_LARGE,         // over 255 colours: with entry 0 black, the editor's 256 entries hold 255
    EMPTY,                     // a width or a height of 0
    TOO_LARGE,                 // over the reader's limit of pixels
    UNALIGNED_WIDTH,           // .img: a width not a multiple of 4 (the game may crash)
    UNMAPPED_COLOUR,           // .img: a compressed pixel past the colours WA.exe's table maps
    UNCOMPRESSED_RLE_LAND,     // .dat: "LND\x1B" without the compressed flag (WA.exe copies nothing)
};

// Both readers give the picture as the editor holds it after loading. Its
// palette count is the file's colours + 1, or the highest pixel + 1 when that
// is more: WA.exe's count can be smaller than the pixels need, whose colours
// are then its zeroed entries.

// An .img as the editor loads it. Raw pixels the file cuts short are 0, and
// so are the ones a compressed stream doesn't reach.
[[nodiscard]] std::expected<PalettedPicture, EditorPictureError> read_editor_img(
    std::span<const std::uint8_t> file, std::uint64_t max_pixels = DEFAULT_MAX_EDITOR_PICTURE_PIXELS);

// A .dat as the editor loads it: the art alone; the spawn points, masks,
// theme and water are not read.
[[nodiscard]] std::expected<PalettedPicture, EditorPictureError> read_editor_dat(
    std::span<const std::uint8_t> file, std::uint64_t max_pixels = DEFAULT_MAX_EDITOR_PICTURE_PIXELS);

}  // namespace wh::assets
