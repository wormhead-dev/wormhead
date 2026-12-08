// SPDX-License-Identifier: GPL-3.0-or-later
#include <recorded_match.hh>
#include <resources/art_files.hh>

#include <wh/filesystem/game_folder.hh>
#include <wh/renderer/art/match_art.hh>

#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <utility>

namespace {

using wh::filesystem::GameFolder;
using wh::game::ArtFiles;
using wh::game::testing::recorded_match;
using wh::game::testing::RecordedMatch;
using wh::testing::SyntheticMatch;
using wh::testing::TempFolder;

}  // namespace

TEST_CASE("a folder without the Gfx archive has no art files", "[game]") {
    const TempFolder temp("wh-app-game-art");
    const auto none = ArtFiles::open(GameFolder(temp.root()), {});
    REQUIRE_FALSE(none);
    CHECK(none.error() == "DATA\\Gfx\\Gfx0.dir doesn't open");
}

TEST_CASE("a folder without the water's archive has no art files", "[game]") {
    const wh::match_setup::test::SyntheticGame game;
    game.archive("DATA\\Gfx\\Gfx0.dir", {});
    const auto none = ArtFiles::open(game.folder(), {});
    REQUIRE_FALSE(none);
    CHECK(none.error() == "DATA\\Gfx\\Water.dir doesn't open");
}

TEST_CASE("a land that doesn't read has no art files", "[game]") {
    const SyntheticMatch match;
    const auto none = ArtFiles::open(match.folder(), {});
    REQUIRE_FALSE(none);
    CHECK(none.error() == "the land doesn't read: its header is cut short");
}

TEST_CASE("a match's art builds from its art files", "[game]") {
    SyntheticMatch match;
    auto files = ArtFiles::open(match.folder(), std::move(match.land_dat));
    REQUIRE(files);

    // Moved, the files still read.
    const ArtFiles kept = std::move(files).value();
    const auto art =
        wh::renderer::build_match_art(kept.files(), {.logic_version = match.built->settings.logic_version});
    REQUIRE(art);
    CHECK(art->sprites != nullptr);
    CHECK(art->land.land.art.width > 0);
    CHECK(art->fonts.at(1).has_value());
}

TEST_CASE("a recorded match's art builds from its art files", "[game]") {
    auto recorded = recorded_match();
    if (!recorded) {
        SKIP("no installed game in " WA_GAME_DIR);
    }

    RecordedMatch& match = recorded.value();
    auto files = ArtFiles::open(GameFolder(WA_GAME_DIR), std::move(match.land_dat));
    REQUIRE(files);

    const auto art =
        wh::renderer::build_match_art(files->files(), {.logic_version = match.built->settings.logic_version});
    REQUIRE(art);
    CHECK(art->sprites != nullptr);
    CHECK(art->land.land.art.width > 0);
    CHECK(art->fonts.at(1).has_value());
}
