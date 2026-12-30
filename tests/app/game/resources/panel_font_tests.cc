// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/match_resources.hh>
#include <resources/panel_font.hh>

#include <wh/assets/text/hud_fonts.hh>
#include <wh/assets/text/language.hh>

#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace {

using wh::game::panel_font_line_height;
using wh::match_setup::test::ArchiveRecord;
using wh::testing::SyntheticMatch;

constexpr std::string_view GFX0 = "DATA\\Gfx\\Gfx0.dir";

// The archive's records that are no fonts, and then `font` under the name of
// every font.
std::vector<ArchiveRecord> records_with(const std::vector<std::uint8_t>& font) {
    std::vector<ArchiveRecord> records = wh::match_setup::test::gfx_records();
    for (const wh::assets::HudFontFile& file : wh::assets::hud_font_files()) {
        records.push_back({std::string(file.file), font});
    }

    return records;
}

}  // namespace

TEST_CASE("the weapon panel's font measures without a match's pictures as it does with them", "[game]") {
    constexpr std::int32_t SCREEN_WIDTH = 640;
    const SyntheticMatch match;
    const auto resources = wh::game::MatchResources::load(
        match.folder(), wh::assets::BASE_LANGUAGE, std::vector(match.land_dat), match.built->settings, SCREEN_WIDTH);
    REQUIRE(resources);
    const auto measured = panel_font_line_height(match.folder());
    REQUIRE(measured);
    CHECK(measured.value() > 0);
    CHECK(measured.value() == resources.value()->panel_line_height());
}

TEST_CASE("the weapon panel's font measures nothing when the files have none, as with them", "[game]") {
    const wh::match_setup::test::SyntheticGame game;
    game.archive(GFX0, wh::match_setup::test::gfx_records());
    CHECK(panel_font_line_height(game.folder()) == 0);
}

TEST_CASE("why the weapon panel's font has no measure is said in words", "[game]") {
    const wh::match_setup::test::SyntheticGame game;

    SECTION("no archive") {
        CHECK(panel_font_line_height(game.folder()).error() == "DATA\\Gfx\\Gfx0.dir doesn't open");
    }

    SECTION("a font that doesn't read") {
        game.archive(GFX0, records_with({1, 2, 3}));
        CHECK(panel_font_line_height(game.folder()).error() == "the weapon panel's font doesn't read");
    }
}
