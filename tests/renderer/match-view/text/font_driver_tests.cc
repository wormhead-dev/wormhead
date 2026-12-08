// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::FontTextDriver and text_image_size: the match's
// fonts behind the display driver's string drawing and measuring, and a text
// picture's size.
#include <wh/renderer/match_view/text/font_driver.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

using wh::renderer::match_view::FontTextDriver;
using wh::renderer::match_view::TextImageSize;
using wh::renderer::match_view::TextSizeError;

namespace {

// A FNT record with one colour and one glyph: 'A', 3 wide and 2 high, one
// row down in a cell of 10.
std::vector<std::uint8_t> record() {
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
    char_map['A'] = 1;
    bytes.insert(bytes.end(), char_map.begin(), char_map.end());
    u16(10);  // the cell
    u16(1);   // one glyph
    align4();
    u16(0);  // left
    u16(1);  // top
    u16(3);  // width
    u16(2);  // height
    u32(0);  // its pixels' offset
    bytes.insert(bytes.end(), {1, 1, 1, 1, 0, 1});
    align4();
    const auto size = static_cast<std::uint32_t>(bytes.size());

    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes.at(4 + byte) = static_cast<std::uint8_t>(size >> (8 * byte));
    }

    return bytes;
}

wh::assets::Font font() {
    wh::assets::PaletteRegistry registry(1, 254);
    auto read = wh::assets::read_font(record(), registry);
    REQUIRE(read.has_value());
    return std::move(*read);
}

}  // namespace

TEST_CASE("the driver draws with the font of the id's low word, forward or backward", "[font-driver]") {
    const wh::assets::Font face = font();
    const std::array<const wh::assets::Font*, 2> fonts{nullptr, &face};
    FontTextDriver driver(fonts);
    CHECK(driver.font(2) == &face);
    CHECK(driver.font(1) == nullptr);
    CHECK(driver.font(3) == nullptr);  // past the table given
    CHECK(driver.font(0) == nullptr);

    wh::renderer::IndexedSurface surface(20, 12);
    const auto drawn = driver.draw_string(2, surface, 1, 0, "AA");
    REQUIRE(drawn.has_value());
    CHECK(drawn.value().stopped_at == 2);
    CHECK(drawn.value().width == 8);  // two glyphs and a column after each
    CHECK(drawn.value().height == 10);
    CHECK(surface.at(1, 1) != 0);  // the glyph one row down
    CHECK(surface.at(1, 0) == 0);

    // Bit 1 of the third byte draws backward from x.
    wh::renderer::IndexedSurface backward(20, 12);
    const auto back = driver.draw_string(2 | 0x20000, backward, 10, 0, "A");
    REQUIRE(back.has_value());
    CHECK(back.value().stopped_at == -1);
    CHECK(backward.at(7, 1) != 0);

    // Past the bottom WA.exe stops with the height written and the width not.
    const auto low = driver.draw_string(2, surface, 0, 5, "A");
    REQUIRE(low.has_value());
    CHECK(low.value().stopped_at == 0);
    CHECK(low.value().width == 0);
    CHECK(low.value().height == 10);

    CHECK_FALSE(driver.draw_string(1, surface, 0, 0, "A").has_value());
    CHECK(driver.char_advance(2, 'A') == 4);
    CHECK(driver.char_advance(2, ' ') == 3);  // a fifth of the cell, and one
    CHECK_FALSE(driver.char_advance(2, 'B').has_value());
    CHECK_FALSE(driver.char_advance(1, 'A').has_value());
}

TEST_CASE("the table holds 31 fonts whatever is given", "[font-driver]") {
    const wh::assets::Font face = font();
    std::vector<const wh::assets::Font*> fonts(32, &face);
    const FontTextDriver driver(fonts);
    CHECK(driver.font(31) == &face);
    CHECK(driver.font(32) == nullptr);
}

TEST_CASE("a text picture is kind characters of the style's widest, or -kind pixels, a pixel taller", "[font-driver]") {
    const wh::assets::Font face = font();
    std::vector<const wh::assets::Font*> fonts(31, nullptr);
    fonts.at(0) = &face;  // style 0's first font is 1
    const FontTextDriver driver(fonts);
    CHECK(wh::renderer::match_view::text_image_size(driver, 5, 0, 640) ==
          TextImageSize{.width = 5 * 4 + 7, .height = 11});
    CHECK(wh::renderer::match_view::text_image_size(driver, -100, 0, 640) == TextImageSize{.width = 100, .height = 11});
    // Wider than the surface: as wide as it, a line taller for each width more.
    CHECK(wh::renderer::match_view::text_image_size(driver, -1280, 0, 640) ==
          TextImageSize{.width = 640, .height = 21});
    CHECK(wh::renderer::match_view::text_image_size(driver, -1281, 0, 640) ==
          TextImageSize{.width = 640, .height = 31});
    CHECK(wh::renderer::match_view::text_image_size(driver, 5, 1, 640).error() == TextSizeError::NO_FONT);
    CHECK(wh::renderer::match_view::text_image_size(driver, 5, 5, 640).error() == TextSizeError::STYLE_OUT_OF_TABLE);
    CHECK(wh::renderer::match_view::text_image_size(driver, 5, -1, 640).error() == TextSizeError::STYLE_OUT_OF_TABLE);
    CHECK(wh::renderer::match_view::text_image_size(driver, 5, 0, 0).error() == TextSizeError::NO_SURFACE);
}
