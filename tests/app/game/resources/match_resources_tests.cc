// SPDX-License-Identifier: GPL-3.0-or-later
#include <recorded_match.hh>
#include <resources/art_pictures.hh>
#include <resources/match_resources.hh>

#include <wh/assets/text/language.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/ids/weapon.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/match_view/match_view.hh>

#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {

using wh::assets::BASE_LANGUAGE;
using wh::filesystem::GameFolder;
using wh::game::art_picture_id;
using wh::game::ArtPicture;
using wh::game::MatchResources;
using wh::game::testing::recorded_match;
using wh::game::testing::RecordedMatch;
using wh::match_setup::test::ArchiveRecord;
using wh::testing::SyntheticMatch;

constexpr std::int32_t SCREEN_WIDTH = 640;
constexpr std::int32_t WIND_BAR_WIDTH = 181;
constexpr std::int32_t WIND_BAR_HEIGHT = 17;
constexpr std::size_t BAZOOKA = 1;
// The recording has two teams.
constexpr std::size_t TEAMS = 2;

// Why the match's resources don't load from the folder as it is now.
std::string refusal(const SyntheticMatch& match, std::int32_t width = SCREEN_WIDTH) {
    const auto none =
        MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat), match.built->settings, width);
    REQUIRE_FALSE(none);
    return none.error();
}

}  // namespace

TEST_CASE("a match's resources load from a written game folder", "[game]") {
    const SyntheticMatch match;
    auto made = MatchResources::load(match.folder(), BASE_LANGUAGE, std::vector(match.land_dat), match.built->settings,
                                     SCREEN_WIDTH);
    REQUIRE(made);
    MatchResources& resources = **made;
    CHECK(resources.art().sprites != nullptr);
    CHECK_FALSE(resources.sky_column().empty());
    CHECK_FALSE(resources.language().weapon_names().empty());

    const auto frame = resources.for_frame();
    CHECK(frame.name_line_height > 0);
    REQUIRE(frame.weapon_icons.size() == wh::ids::WEAPON_COUNT);
    REQUIRE(frame.target_pictures.size() == wh::game::TARGET_PICTURE_COUNT);
    CHECK(frame.target_pictures.front().width > 0);

    for (std::size_t team = 0; team < TEAMS; ++team) {
        CHECK(frame.flags.at(team).has_value());
    }

    CHECK_FALSE(frame.flags.at(TEAMS).has_value());
    CHECK(resources.find(frame.flags.at(0).value()).has_value());
    CHECK(resources.find(frame.target_pictures.front().image).has_value());
    CHECK(resources.find(art_picture_id(ArtPicture::SKY)).has_value());
    CHECK(resources.find(frame.timer.box_image()).has_value());
    CHECK(resources.find(frame.panel.bar_image(1)).has_value());
}

// Each section writes a game folder of its own, which is slow: two tests
// share the sections.
TEST_CASE("why a match's resources don't load is said in words: the land, the screen, the recording", "[game]") {
    SyntheticMatch match;

    SECTION("a land that doesn't read") {
        match.land_dat.clear();
        CHECK(refusal(match) == "the land doesn't read: its header is cut short");
    }

    SECTION("a screen with no width") { CHECK(refusal(match, 0) == "the match's text doesn't fit a screen 0 wide"); }

    SECTION("a recording older than the art that is read") {
        constexpr std::int32_t OLD_LOGIC = 32;
        match.built->settings.logic_version = OLD_LOGIC;
        CHECK(refusal(match) ==
              "the match's art doesn't build: logic version 32 draws from the GfxC archive; replays that old aren't "
              "supported");
    }
}

TEST_CASE("why a match's resources don't load is said in words: the water, the fonts, a sprite", "[game]") {
    SyntheticMatch match;

    SECTION("water without its fill") {
        match.game.archive("DATA\\Gfx\\Water.dir", {});
        CHECK(refusal(match) == "the match's art doesn't build: Water.dir has no fill.img");
    }

    SECTION("no fonts") {
        std::vector<ArchiveRecord> gfx = wh::match_setup::test::gfx_records();
        wh::testing::add_sprites(gfx, wh::assets::gfx_sprites());
        wh::testing::add_sprites(gfx, wh::assets::bungee_sprites());
        match.game.archive("DATA\\Gfx\\Gfx0.dir", gfx);
        CHECK(refusal(match) == "the game's files have no font for the match's text");
    }

    SECTION("a sprite that doesn't read") {
        std::vector<ArchiveRecord> gfx = wh::match_setup::test::gfx_records();
        gfx.push_back({"cdrom.spr", {1, 2, 3}});
        match.game.archive("DATA\\Gfx\\Gfx0.dir", gfx);
        CHECK(refusal(match) == "the match's art doesn't build: sprite 1 doesn't read");
    }
}

TEST_CASE("a match whose theme is missing has no resources", "[game]") {
    const SyntheticMatch match;
    // The same game without any theme's archive.
    const wh::match_setup::test::SyntheticGame bare;
    for (const std::string_view archive : {"DATA\\Gfx\\Gfx0.dir", "DATA\\Gfx\\Water.dir"}) {
        bare.write(archive, match.folder().read(archive).value());
    }

    const auto none = MatchResources::load(bare.folder(), BASE_LANGUAGE, std::vector(match.land_dat),
                                           match.built->settings, SCREEN_WIDTH);
    REQUIRE_FALSE(none);
    CHECK(none.error() == "the match's art doesn't build: the theme's Level.dir is missing");
}

TEST_CASE("a recorded match's resources load from the game's files", "[game]") {
    auto recorded = recorded_match();
    if (!recorded) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    RecordedMatch& match = recorded.value();
    auto made = MatchResources::load(GameFolder(WA_GAME_DIR), BASE_LANGUAGE, std::move(match.land_dat),
                                     match.built->settings, SCREEN_WIDTH);
    REQUIRE(made);
    MatchResources& resources = **made;
    CHECK(resources.art().sprites != nullptr);
    CHECK_FALSE(resources.sky_column().empty());

    const auto frame = resources.for_frame();
    CHECK(frame.wind_bar.width() == WIND_BAR_WIDTH);
    CHECK(frame.wind_bar.height() == WIND_BAR_HEIGHT);
    CHECK(frame.left_arrows.width > 0);
    CHECK(frame.right_arrows.width > 0);
    CHECK(frame.name_line_height > 0);
    REQUIRE(frame.weapon_icons.size() == wh::ids::WEAPON_COUNT);
    CHECK(frame.weapon_icons[BAZOOKA].has_value());
    CHECK(frame.strip_icons.front().has_value());
    REQUIRE(frame.target_pictures.size() == wh::game::TARGET_PICTURE_COUNT);
    CHECK(frame.target_pictures.front().width > 0);

    // Each team has its flag, and no team past them.
    for (std::size_t team = 0; team < TEAMS; ++team) {
        CHECK(frame.flags.at(team).has_value());
    }

    CHECK_FALSE(frame.flags.at(TEAMS).has_value());

    // Every picture the frame names is found by its number.
    CHECK(resources.find(frame.wind_bar_image).has_value());
    CHECK(resources.find(frame.flags.at(0).value()).has_value());
    CHECK(resources.find(frame.target_pictures.front().image).has_value());
    CHECK(resources.find(art_picture_id(ArtPicture::SKY)).has_value());
    CHECK(resources.find(frame.timer.box_image()).has_value());
    CHECK(resources.find(frame.panel.bar_image(1)).has_value());
}

TEST_CASE("a match whose land doesn't read has no resources", "[game]") {
    auto recorded = recorded_match();
    if (!recorded) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    const auto none = MatchResources::load(GameFolder(WA_GAME_DIR), BASE_LANGUAGE, {}, recorded.value().built->settings,
                                           SCREEN_WIDTH);
    REQUIRE_FALSE(none);
    CHECK(none.error() == "the land doesn't read: its header is cut short");
}
