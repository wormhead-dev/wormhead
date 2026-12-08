// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::program_bitmap -- a bitmap resource (RT_BITMAP) of a Windows
// program, as WA.exe reads its own front-end pictures from its module: the
// resource's bytes are a BMP without its 14-byte file header, a device-
// independent bitmap. The resource is found by program_resource.
#pragma once

#include <wh/assets/program/program_resource.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets {

// A resource's type id for a bitmap.
inline constexpr std::uint32_t RT_BITMAP_TYPE = 2;
// A BMP file's own header, ahead of the resource's bytes.
inline constexpr std::size_t BMP_FILE_HEADER_SIZE = 14;

// The bytes of bitmap resource `id` in `program`, a view into it.
[[nodiscard]] std::expected<std::span<const std::uint8_t>, ProgramError> program_bitmap(
    std::span<const std::uint8_t> program, std::uint32_t id);

// A bitmap resource's bytes as a BMP file: the file header ahead of them,
// whose offset to the pixels is past the info header, the three colour masks
// a 40-byte one with BI_BITFIELDS has after it, and the colour table
// (biClrUsed entries, or 1 << biBitCount up to 8 bits). Resource bytes too
// short for an info header leave the offset at their end.
[[nodiscard]] std::vector<std::uint8_t> bmp_file_of(std::span<const std::uint8_t> resource);

}  // namespace wh::assets
