// SPDX-License-Identifier: GPL-3.0-or-later
// The menu tests' font: a FNT record whose letters and digits share one
// glyph, 3 wide and 2 high one row down in a cell of 10, in colour 1. A
// character advances 4, a space 3 (10 / 5 + 1).
#pragma once

#include <wh/assets/text/font.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

namespace wh::renderer::match_view::testing {

inline constexpr std::int32_t MENU_GLYPH_ADVANCE = 4;
inline constexpr std::int32_t MENU_SPACE_ADVANCE = 3;
inline constexpr std::int32_t MENU_LINE_HEIGHT = 10;

inline std::vector<std::uint8_t> menu_font_record() {
    std::vector<std::uint8_t> bytes;
    const auto u16 = [&](std::uint32_t value) {
        bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
        bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    };
    const auto u32 = [&](std::uint32_t value) {
        u16(value & 0xFFFF);
        u16(value >> 16);
    };
    const auto align4 = [&] {
        while (bytes.size() % 4 != 0) {
            bytes.push_back(0);
        }
    };
    u32(0x1A544E46);
    u32(0);  // the size, patched below
    u16(0x8008);
    u16(1);
    bytes.insert(bytes.end(), {200, 0, 0});
    std::array<std::uint8_t, 256> char_map{};

    for (std::size_t character = '0'; character <= 'z'; ++character) {
        char_map.at(character) = 1;
    }

    char_map.at(' ') = 0;
    bytes.insert(bytes.end(), char_map.begin(), char_map.end());
    u16(MENU_LINE_HEIGHT);
    u16(1);  // one glyph
    align4();
    u16(0);  // left
    u16(1);  // top
    u16(3);  // width
    u16(2);  // height
    u32(0);  // its pixels' offset
    bytes.insert(bytes.end(), {1, 1, 1, 1, 1, 1});
    align4();
    const auto size = static_cast<std::uint32_t>(bytes.size());

    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes.at(4 + byte) = static_cast<std::uint8_t>(size >> (8 * byte));
    }

    return bytes;
}

inline assets::Font menu_font() {
    assets::PaletteRegistry registry(1, 254);
    auto read = assets::read_font(menu_font_record(), registry);
    REQUIRE(read.has_value());
    return std::move(*read);
}

}  // namespace wh::renderer::match_view::testing
