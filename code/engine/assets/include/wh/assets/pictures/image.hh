// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::image -- WA.exe 3.8.1's .img pictures: the records named
// *.img in the .dir archives and the three layers of land.dat.
//
// Layout, little endian:
//   "IMG\x1A"  u32 length (counted from the magic)
//   u16 flags: the low byte is the bit depth (1 or 8), 0x4000 compressed,
//       0x8000 a palette follows. When flags has any of the bits 0x3FF6 set,
//       the two bytes are instead the start of a NUL-terminated description,
//       and the real flags follow its NUL.
//   [palette] u16 count, count RGB triples
//   u16 width, u16 height
//   [alignment] the archive loaders skip to the next multiple of 4 of the
//       record here; land.dat's reader does not
//   pixels: compressed, one rle stream that fills the buffer row after row,
//       stride included, through the palette's index table; otherwise one
//       row of (bits * width + 7) / 8 bytes per row, and an 8-bit picture
//       with a palette is then mapped through the table in place.
// Each palette colour is given an index by the caller's PaletteRegistry,
// and the pixels hold those indices: file pixel value v maps to the index of
// colour v - 1, and 0 stays 0 (transparent).
//
// A row that runs past the end of the input is cut short and the rest stays
// 0, which is what WA.exe's short reads leave; the masks.img of GfxC-1.0.dir
// and GfxC-3.0.dir loses its last byte this way.
#pragma once

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/pictures/rgb.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace wh::assets {

inline constexpr std::uint32_t IMAGE_MAGIC = 0x1A474D49;  // "IMG\x1A"

// How the picture is aligned after its size: the archive loaders align to
// a DWORD, land.dat's reader not at all (NONE).
enum class PixelAlignment : std::uint8_t {
    NONE,
    DWORD,
};

enum class ImageFlag : std::uint16_t {
    DEPTH_MASK = 0x00FF,
    DESCRIPTION_MARKERS = 0x3FF6,  // any of these: the flags word is text
    COMPRESSED = 0x4000,
    PALETTE = 0x8000,
};

// What the game allocates past a picture's rows; a compressed picture may
// decode into it.
inline constexpr std::size_t IMAGE_SLACK = 32;
// The most colours the game's 764-byte buffer for a picture's palette holds.
inline constexpr std::size_t MAX_IMAGE_PALETTE = 254;
// The most compressed pixel bytes the game reads for one picture.
inline constexpr std::size_t MAX_COMPRESSED_PIXELS = 0xC0000;
// This library's limit on stride * height, 16 MB (4096 x 4096 at 8 bits).
// The game's size wraps above 4 GB, and it cannot load a picture anywhere near
// that. The largest retail picture, land.dat's art, is
// 1.3 MB, and a header of a few bytes asks for up to this much.
inline constexpr std::uint64_t MAX_IMAGE_BYTES = 0x1000000;

struct Image {
    std::uint16_t flags = 0;
    std::uint8_t bits_per_pixel = 0;  // 1 or 8
    std::uint16_t width = 0;
    std::uint16_t height = 0;
    std::size_t stride = 0;  // bytes per row: ((bits * width + 7) / 8) rounded up to 4
    std::string description;
    std::vector<Rgb> palette;  // the file's colours, in file order
    // stride * height bytes of rows, then image_slack bytes, as WA.exe
    // allocates them. 1-bit rows hold pixel x in bit (x & 7) of byte x / 8.
    std::vector<std::uint8_t> pixels;

    [[nodiscard]] bool compressed() const { return (flags & std::to_underlying(ImageFlag::COMPRESSED)) != 0; }

    [[nodiscard]] bool has_palette() const { return (flags & std::to_underlying(ImageFlag::PALETTE)) != 0; }

    [[nodiscard]] std::span<const std::uint8_t> row(std::uint16_t y) const;
    // The pixel at (x, y), or 0 outside the picture, as the game reads a
    // 1-bit or an 8-bit picture's pixel.
    [[nodiscard]] std::uint8_t pixel(std::int32_t x, std::int32_t y) const;
};

enum class ImageError : std::uint8_t {
    TRUNCATED_HEADER,          // the header, or the alignment before the pixels, runs past the input
    BAD_MAGIC,                 // not "IMG\x1A" (WA.exe returns no picture)
    UNTERMINATED_DESCRIPTION,  // no NUL before the end (WA.exe reads forever)
    TRUNCATED_PALETTE,         // the palette runs past the input
    PALETTE_TOO_LARGE,         // over max_image_palette colours (the game may crash)
    UNSUPPORTED_BIT_DEPTH,     // neither 1 nor 8 (WA.exe returns no picture)
    TOO_LARGE,                 // over the reader's limit of rows (max_image_bytes unless given)
    EMPTY_REMAPPED_IMAGE,  // an uncompressed 8-bit picture with a palette and no pixels (WA.exe loops 2^32 times)
    COMPRESSED_WITHOUT_PALETTE,  // WA.exe decodes through an index table it never filled
    LENGTH_INSIDE_HEADER,  // the length ends before the pixels start
    COMPRESSED_TOO_LARGE,  // over max_compressed_pixels bytes of compressed pixels
    TRUNCATED_PIXELS,  // the compressed pixels have no end code
    PIXEL_COPY_BEFORE_START,  // a copy reaches before the first pixel
    PIXELS_OVERFLOW,  // the compressed pixels overrun the allocation
};

struct ImageRead {
    Image image;
    std::size_t size = 0;  // the bytes WA.exe's reader consumed (where land.dat's next layer starts)
};

// Reads one picture from the start of `input`, adding its colours to
// `registry`. The colours are added before the size is read, so a picture
// that fails after its palette has still added them, as in WA.exe. A
// picture over `max_bytes` of rows is refused.
[[nodiscard]] std::expected<ImageRead, ImageError> read_image(std::span<const std::uint8_t> input,
                                                              PaletteRegistry& registry, PixelAlignment alignment,
                                                              std::uint64_t max_bytes = MAX_IMAGE_BYTES);

}  // namespace wh::assets
