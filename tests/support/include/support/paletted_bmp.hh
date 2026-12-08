// SPDX-License-Identifier: GPL-3.0-or-later
// An uncompressed 8-bit BMP with a whole colour table, as the game's own
// pictures are, for the tests of what reads them.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <support/bytes_builder.hh>

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::assets::test {

inline constexpr std::size_t PALETTED_BMP_COLOURS = 256;

// `width` by `height` with `table`, every pixel `fill` but the top left
// one, `corner`.
inline Bytes paletted_bmp(std::int32_t width, std::int32_t height, std::span<const Rgb, PALETTED_BMP_COLOURS> table,
                          std::uint8_t fill, std::uint8_t corner) {
    constexpr std::size_t HEADERS = 54;
    constexpr std::size_t INFO_HEADER = 40;
    constexpr std::size_t ENTRY = 4;
    const auto stride = (static_cast<std::size_t>(width) + 3) & ~std::size_t{3};
    const std::size_t pixels = stride * static_cast<std::size_t>(height);
    const std::size_t table_end = HEADERS + (PALETTED_BMP_COLOURS * ENTRY);
    BytesBuilder file;
    file.text("BM").u32(static_cast<std::uint32_t>(table_end + pixels)).u32(0).u32(table_end);
    file.u32(INFO_HEADER).u32(static_cast<std::uint32_t>(width)).u32(static_cast<std::uint32_t>(height));
    file.u16(1).u16(8).u32(0).u32(static_cast<std::uint32_t>(pixels)).u32(0).u32(0);
    file.u32(PALETTED_BMP_COLOURS).u32(0);
    for (const Rgb& colour : table) {
        file.u8(colour.blue).u8(colour.green).u8(colour.red).u8(0);
    }

    // Bottom row first: the top row, with its corner, is the last.
    for (std::int32_t row = 0; row < height; ++row) {
        for (std::int32_t column = 0; column < width; ++column) {
            file.u8(row == height - 1 && column == 0 ? corner : fill);
        }

        file.zeros(stride - static_cast<std::size_t>(width));
    }

    return file.take();
}

}  // namespace wh::assets::test
