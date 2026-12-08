// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::register_hud_fonts: the HUD fonts from the Gfx archive into
// the sprites' bank, the extensions ramped to their UI colour, the clock's
// two built glyphs.
#include <wh/renderer/art/match_fonts.hh>

#include <support/font_record.hh>
#include <support/test_archive.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <variant>
#include <vector>

using wh::assets::FontError;
using wh::assets::PaletteRegistry;
using wh::renderer::FontTable;
using wh::renderer::NamedFile;
using wh::renderer::UiPalette;
using wh::renderer::testing::font_record;
using wh::renderer::testing::GlyphRecord;
using wh::renderer::testing::test_archive;

namespace {

constexpr std::size_t EXTENSION_GLYPHS = 60;

std::vector<std::uint8_t> letter_font() { return font_record(10, {{.character = 'A', .width = 3, .height = 2}}); }

std::vector<std::uint8_t> clock_font(bool with_dash = true) {
    std::vector<GlyphRecord> glyphs{{.character = '8', .width = 3, .height = 2},
                                    {.character = ':', .width = 3, .height = 2}};

    if (with_dash) {
        glyphs.push_back({.character = '-', .width = 3, .height = 2});
    }

    return font_record(10, glyphs);
}

// A cell of ink for each of the 60 extension characters, 10 by 10.
std::vector<std::uint8_t> extension_file(std::uint8_t ink = 200) {
    return std::vector<std::uint8_t>(EXTENSION_GLYPHS * 10 * 10, ink);
}

UiPalette ui() {
    UiPalette table{};
    table.at(1) = 2;  // font 1's colour slot: the bank's red
    table.at(8) = 1;  // the clock's background
    return table;
}

}  // namespace

TEST_CASE("the fonts register with their extensions and the clock's glyphs", "[match-fonts]") {
    const auto gfx = test_archive({{.name = "smlred1.fnt", .record = letter_font()},
                                   {.name = "medwht1.fnt", .record = letter_font()},
                                   {.name = "digiwht.fnt", .record = clock_font()}});
    const auto sml = extension_file();
    const std::array<NamedFile, 1> extensions{{{.path = R"(Data\Gfx\FontExt\sml2.fex)", .bytes = sml}}};
    FontTable fonts;
    PaletteRegistry bank(1, 105);
    REQUIRE(wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), extensions).has_value());
    REQUIRE(fonts.at(0).has_value());
    CHECK(fonts.at(0).value().glyphs().size() == 1 + EXTENSION_GLYPHS);
    CHECK(fonts.at(1).has_value() == false);  // the archive has no smlblu1.fnt
    REQUIRE(fonts.at(22).has_value());
    CHECK(fonts.at(22).value().glyphs().size() == 1);  // no med2.fex
    REQUIRE(fonts.at(27).has_value());
    CHECK(fonts.at(27).value().glyph_for('.').has_value());
    CHECK(fonts.at(27).value().glyph_for(';').has_value());
    CHECK_FALSE(bank.added().empty());
}

TEST_CASE("a font already there stays, and adds no colours", "[match-fonts]") {
    const auto gfx = test_archive({{.name = "smlred1.fnt", .record = letter_font()}});
    FontTable fonts;
    PaletteRegistry first(1, 105);
    fonts.at(0) = wh::assets::read_font(letter_font(), first).value();
    PaletteRegistry bank(1, 105);
    // UI entries outside the bank, or on an index it has not used, ramp to black.
    UiPalette outside = ui();
    outside.at(1) = 200;
    const auto sml = extension_file();
    const std::array<NamedFile, 1> extensions{{{.path = R"(Data\Gfx\FontExt\sml2.fex)", .bytes = sml}}};
    REQUIRE(wh::renderer::register_hud_fonts(fonts, gfx, bank, outside, extensions).has_value());
    CHECK(bank.added().empty());
    CHECK(fonts.at(0).value().glyphs().size() == 1 + EXTENSION_GLYPHS);
    FontTable unused_fonts;
    UiPalette unused = ui();
    unused.at(1) = 50;
    REQUIRE(wh::renderer::register_hud_fonts(unused_fonts, gfx, bank, unused, extensions).has_value());
    CHECK(unused_fonts.at(0).value().glyphs().size() == 1 + EXTENSION_GLYPHS);
    FontTable below_fonts;
    UiPalette below = ui();
    below.at(1) = 0;  // under the bank's first index
    REQUIRE(wh::renderer::register_hud_fonts(below_fonts, gfx, bank, below, extensions).has_value());
    CHECK(below_fonts.at(0).value().glyphs().size() == 1 + EXTENSION_GLYPHS);
}

TEST_CASE("a font, an extension or the clock that fails stops with its id", "[match-fonts]") {
    PaletteRegistry bank(1, 105);
    const std::array<NamedFile, 0> none{};
    {
        const auto gfx = test_archive({{.name = "smlred1.fnt", .record = {1, 2, 3}}});
        FontTable fonts;
        const auto failed = wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), none);
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().id == 1);
        CHECK(std::holds_alternative<FontError>(failed.error().error));
    }

    {
        const auto gfx = test_archive({{.name = "smlred1.fnt", .record = letter_font(), .extra_size = 0x100000}});
        FontTable fonts;
        const auto failed = wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), none);
        REQUIRE_FALSE(failed.has_value());
        CHECK(std::holds_alternative<wh::assets::RecordError>(failed.error().error));
    }

    {
        const auto gfx = test_archive({{.name = "smlred1.fnt", .record = letter_font()}});
        const auto blank = extension_file(0);
        const std::array<NamedFile, 1> extensions{{{.path = R"(Data\Gfx\FontExt\sml2.fex)", .bytes = blank}}};
        FontTable fonts;
        const auto failed = wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), extensions);
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().error == decltype(failed.error().error){FontError::EXTENSION_BLANK_CELL});
    }

    {
        // A font of 200 glyphs has no room left for the extension's 60.
        std::vector<GlyphRecord> many;

        for (std::uint16_t character = 1; character <= 200; ++character) {
            many.push_back({.character = static_cast<std::uint8_t>(character), .width = 1, .height = 1});
        }

        const auto gfx = test_archive({{.name = "smlred1.fnt", .record = font_record(10, many)}});
        const auto sml = extension_file();
        const std::array<NamedFile, 1> extensions{{{.path = R"(Data\Gfx\FontExt\sml2.fex)", .bytes = sml}}};
        FontTable fonts;
        const auto failed = wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), extensions);
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().error == decltype(failed.error().error){FontError::EXTENSION_PAST_CHARMAP});
    }

    {
        const auto gfx = test_archive({{.name = "digiwht.fnt", .record = clock_font(false)}});
        FontTable fonts;
        const auto failed = wh::renderer::register_hud_fonts(fonts, gfx, bank, ui(), none);
        REQUIRE_FALSE(failed.has_value());
        CHECK(failed.error().id == 28);
        CHECK(failed.error().error == decltype(failed.error().error){FontError::MISSING_CLOCK_GLYPHS});
    }
}
