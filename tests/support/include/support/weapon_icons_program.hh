// SPDX-License-Identifier: GPL-3.0-or-later
// A made-up WA.exe holding the icon of each weapon that has one, for the
// tests of the pages that show them: every icon 32 by 32 pixels of one colour.
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/program/program_bitmap.hh>
#include <wh/ids/weapon_icons.hh>

#include <support/bytes_builder.hh>
#include <support/paletted_bmp.hh>
#include <support/program_file.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::assets::test {

inline constexpr std::int32_t WEAPON_ICON_PIXELS = 32;
inline constexpr std::uint8_t WEAPON_ICON_FILL = 1;
inline constexpr Rgb WEAPON_ICON_COLOUR{.red = 0xFF, .green = 0x40, .blue = 0x20};

// The icons' resources, without the icon of resource `left_out`.
inline std::vector<ProgramBitmap> weapon_icon_resources(std::optional<std::uint16_t> left_out = std::nullopt) {
    std::array<Rgb, PALETTED_BMP_COLOURS> table{};
    table.at(WEAPON_ICON_FILL) = WEAPON_ICON_COLOUR;
    const Bytes file = paletted_bmp(WEAPON_ICON_PIXELS, WEAPON_ICON_PIXELS, table, WEAPON_ICON_FILL, WEAPON_ICON_FILL);
    const Bytes resource(file.begin() + static_cast<std::ptrdiff_t>(BMP_FILE_HEADER_SIZE), file.end());
    std::vector<ProgramBitmap> bitmaps;
    for (const std::uint16_t id : ids::WEAPON_ICON_RESOURCES) {
        if (id != ids::NO_WEAPON_ICON && id != left_out) {
            bitmaps.push_back({.id = id, .bytes = resource});
        }
    }

    return bitmaps;
}

// The program, without the icon of resource `left_out`.
inline Bytes weapon_icons_program(std::optional<std::uint16_t> left_out = std::nullopt) {
    return program_file(weapon_icon_resources(left_out));
}

}  // namespace wh::assets::test
