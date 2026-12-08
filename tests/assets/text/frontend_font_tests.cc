// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::frontend_font: ink boxes, advances, the fallback band, the
// by-code top normalisation, blank bands, measuring, layout, tabs, the font
// table and the colour ramp.
#include <wh/assets/text/frontend_font.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string_view>
#include <vector>

using wh::assets::BmpPicture;
using wh::assets::FontCharset;
using wh::assets::FrontendFont;
using wh::assets::GameFont;
using wh::assets::GameFontError;
using wh::assets::TextGlyph;
using wh::assets::TextSize;

namespace {

using Rows = std::vector<std::vector<std::uint8_t>>;

BmpPicture sheet(const Rows& rows) {
    BmpPicture picture;
    picture.width = static_cast<std::int32_t>(rows.front().size());
    picture.height = static_cast<std::int32_t>(rows.size());
    picture.source_bits = 8;

    for (const auto& row : rows) {
        picture.pixels.insert(picture.pixels.end(), row.begin(), row.end());
    }

    return picture;
}

constexpr std::array<std::uint8_t, 2> LETTERS{'A', 'B'};

// Bands of 4 rows: 'A', 'B', then the fallback band.
const Rows THREE_BANDS{
    {0, 0, 0, 0},       {0, 0xFF, 0xFF, 0}, {0, 0xFF, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
    {0xFE, 0, 0, 0xFE}, {0, 0, 0, 0},       {0xFC, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0xFC},
};

GameFont build(const Rows& rows, std::int32_t cell, std::int32_t spacing, bool all_codes) {
    auto font = wh::assets::build_game_font(sheet(rows), cell, LETTERS, spacing, all_codes);
    REQUIRE(font.has_value());
    return std::move(*font);
}

}  // namespace

TEST_CASE("a glyph is its band's ink box and advances by its width plus the spacing", "[frontend_font]") {
    const GameFont font = build(THREE_BANDS, 4, 1, true);
    const auto& a = font.glyph('A');
    CHECK(a.present);
    CHECK(a.top == 1);
    CHECK(a.width == 2);
    CHECK(a.height == 2);
    CHECK(a.advance == 3);
    CHECK(a.band == 0);
    CHECK(a.pixels == std::vector<std::uint8_t>{0xFF, 0xFF, 0xFF, 0});
    const auto& b = font.glyph('B');
    CHECK(b.top == 2);
    CHECK(b.width == 4);
    CHECK(b.height == 1);
    CHECK(b.advance == 5);
    CHECK(font.max_glyph_height() == 5);
    CHECK(font.cell_height() == 4);
}

TEST_CASE("codes outside the charset take the band after it", "[frontend_font]") {
    const GameFont font = build(THREE_BANDS, 4, 1, true);
    CHECK(font.glyph('C').band == 2);
    CHECK(font.glyph(0).band == 2);  // NUL never matches the charset
    CHECK(font.glyph(0x20).advance == 1);
    CHECK_FALSE(font.glyph(0x20).present);
    CHECK(font.glyph(0xA0).advance == 1);
    CHECK_FALSE(font.glyph('\r').present);
    CHECK(font.glyph('\r').advance == 0);
    CHECK_FALSE(font.glyph(0x0B).present);
    // 2 spaces at 1, A 3, B 5, 250 fallback glyphs at 5: 1260 / 254.
    CHECK(font.average_advance() == 4);

    const GameFont plain = build(THREE_BANDS, 4, 1, false);
    CHECK_FALSE(plain.glyph('C').present);
    CHECK(plain.glyph('C').advance == 0);
}

TEST_CASE("bands past the sheet give no glyph", "[frontend_font]") {
    const GameFont font = build(Rows(THREE_BANDS.begin(), THREE_BANDS.begin() + 4), 4, 0, true);
    CHECK(font.glyph('A').present);
    CHECK_FALSE(font.glyph('B').present);
    CHECK(font.glyph('B').advance == 0);
}

TEST_CASE("tops are lowered by code index, not by character", "[frontend_font]") {
    const Rows dotted{{0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
                      {0, 0, 0, 0}, {1, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}};
    const GameFont font = build(dotted, 4, 0, false);
    CHECK(font.glyph('A').top == 1);  // kept: 'A' is code 65
    CHECK(font.glyph(0).top == -1);   // codes 0 and 1 are lowered instead
    CHECK(font.glyph(1).top == -1);
    CHECK(font.glyph(2).top == 0);
}

TEST_CASE("sheets WA.exe would loop on or copy a negative size from are refused", "[frontend_font]") {
    const Rows blank{{0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0}, {0, 0, 0, 0},
                     {1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}};
    const auto failed = wh::assets::build_game_font(sheet(blank), 4, LETTERS, 0, false);
    REQUIRE_FALSE(failed.has_value());
    CHECK(failed.error().error == GameFontError::BLANK_GLYPH);
    CHECK(failed.error().code == 'A');
    CHECK(wh::assets::build_game_font(sheet(THREE_BANDS), 0, LETTERS, 0, false).error().error ==
          GameFontError::BAD_CELL_HEIGHT);
    CHECK(wh::assets::build_game_font(BmpPicture{}, 4, LETTERS, 0, false).error().error == GameFontError::EMPTY_SHEET);
}

TEST_CASE("text is measured and laid out by advances", "[frontend_font]") {
    const GameFont font = build(THREE_BANDS, 4, 1, true);
    CHECK(font.width("AB A") == 3 + 5 + 1 + 3);
    CHECK(font.width(std::string_view("A\0B", 3)) == 3);
    CHECK(font.sprite_size("") == TextSize{1, 6});
    CHECK(font.sprite_size("AB") == TextSize{8, 6});
    CHECK(font.layout("A B") == std::vector<TextGlyph>{{0, 'A', 0, 1}, {2, 'B', 4, 2}});
    CHECK(font.layout("A", 10, 20) == std::vector<TextGlyph>{{0, 'A', 10, 21}});
}

TEST_CASE("tabs jump to the next stop", "[frontend_font]") {
    const GameFont font = build(THREE_BANDS, 4, 1, true);
    CHECK(font.width_with_tabs("A\tB", {}) == 8 * font.average_advance() + 5);
    const std::array<std::int32_t, 1> every_ten{10};
    CHECK(font.width_with_tabs("A\tB", every_ten) == 10 + 5);
    CHECK(font.width_with_tabs("A\t", every_ten, 12) == 20 - 12);
    const std::array<std::int32_t, 3> stops{2, 20, 40};
    CHECK(font.width_with_tabs("A\t", stops) == 20);
    CHECK(font.width_with_tabs("A\t\t\t", stops) == 40);  // past the last stop: the last
    const std::array<std::int32_t, 1> zero{0};
    CHECK(font.width_with_tabs("A\t", zero) == 4);  // a stop of 0 counts as 1
}

TEST_CASE("the 13 fonts as the front end builds them", "[frontend_font]") {
    const auto fonts = wh::assets::frontend_fonts();
    CHECK(fonts[0].file == "Graphics\\StdFont2.bmp");
    CHECK(fonts[0].cell_height == 17);
    CHECK(fonts[3].file == "Graphics\\SmlFont2.bmp");
    CHECK(fonts[3].all_codes);
    CHECK(wh::assets::frontend_font(FrontendFont::NUMBERS_SECOND).file == "Graphics\\Numbers.bmp");
    CHECK(wh::assets::frontend_font(FrontendFont::NUMBERS_WEAPON_EDITOR).cell_height == 23);
    CHECK(wh::assets::frontend_font(FrontendFont::NUM_SMALL).advance_spacing == 1);
    CHECK(wh::assets::frontend_font(FrontendFont::NUM_SMALL_PLAIN).advance_spacing == 0);

    for (std::size_t index = 0; index < fonts.size(); ++index) {
        CHECK(static_cast<std::size_t>(fonts[index].font) == index);
    }

    const auto master = wh::assets::font_charset(FontCharset::MASTER);
    CHECK(master.size() == 220);
    CHECK(master[213] == '\n');
    CHECK(wh::assets::font_charset(FontCharset::DIGITS).size() == 10);
}

TEST_CASE("colours map the four ink indices through the ramp", "[frontend_font]") {
    const auto ramp = wh::assets::text_colour_ramp();
    CHECK(ramp[0] == std::array<std::uint8_t, 4>{252, 253, 254, 255});
    CHECK(ramp[6] == std::array<std::uint8_t, 4>{250, 249, 248, 218});
    CHECK(ramp[15] == std::array<std::uint8_t, 4>{186, 186, 186, 186});
    const auto plain = wh::assets::text_colour_table(0);
    REQUIRE(plain.has_value());
    CHECK_FALSE(plain->has_value());
    CHECK(wh::assets::text_colour_table(16).error() == wh::assets::TextColourError::PAST_RAMP);
    CHECK(wh::assets::text_colour_table(255).error() == wh::assets::TextColourError::PAST_RAMP);
    const auto table = wh::assets::text_colour_table(3);
    REQUIRE(table.has_value());
    REQUIRE(table->has_value());
    const auto& colours = table->value();
    CHECK(colours[0xFC] == 240);
    CHECK(colours[0xFF] == 243);
    CHECK(colours[0xFB] == 0);
    CHECK(colours[5] == 0);
    CHECK(wh::assets::text_colour_table(15).value().value().at(0xFE) == 186);
}

TEST_CASE("a front-end font builds with its table entry's values", "[frontend_font]") {
    // NumSmallPlain: digits in bands of 11 rows, no spacing, no other codes.
    const auto& spec = wh::assets::frontend_font(FrontendFont::NUM_SMALL_PLAIN);
    const auto charset = wh::assets::font_charset(spec.charset);
    Rows rows;
    for (std::size_t digit = 0; digit < charset.size(); ++digit) {
        for (std::int32_t row = 0; row < spec.cell_height; ++row) {
            std::vector<std::uint8_t> pixels(6, 0);

            if (row == static_cast<std::int32_t>(digit % 3) + 1) {
                for (std::size_t column = 0; column <= digit % 5; ++column) {
                    pixels[column] = 0xFD;
                }
            }

            rows.push_back(pixels);
        }
    }

    const auto by_name = wh::assets::build_game_font(sheet(rows), FrontendFont::NUM_SMALL_PLAIN);
    const auto by_values =
        wh::assets::build_game_font(sheet(rows), spec.cell_height, charset, spec.advance_spacing, spec.all_codes);
    REQUIRE(by_name.has_value());
    REQUIRE(by_values.has_value());
    CHECK(by_name->cell_height() == 11);
    CHECK(by_name->max_glyph_height() == by_values->max_glyph_height());
    CHECK(by_name->average_advance() == by_values->average_advance());

    for (std::size_t code = 0; code < 256; ++code) {
        CHECK(by_name->glyph(static_cast<std::uint8_t>(code)) == by_values->glyph(static_cast<std::uint8_t>(code)));
    }

    CHECK(by_name->glyph('4').width == 5);
    CHECK(by_name->glyph('4').advance == 5);
}
