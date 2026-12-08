// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/match_maps.hh>

#include <wh/game/maps/match_map.hh>

#include <support/synthetic_game.hh>
#include <support/synthetic_match.hh>
#include <support/temp_folder.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <thread>

namespace {

using wh::app::MatchMaps;
using wh::match_setup::test::SyntheticGame;
using wh::testing::TempFolder;

constexpr std::uint32_t SEED = 0x1357'9BDF;
constexpr std::uint32_t OTHER_SEED = 0x2468'ACE0;

// The game folder with its theme files.
struct Folder {
    Folder() { wh::testing::install_match_files(game); }

    [[nodiscard]] std::filesystem::path root() const { return game.folder().root(); }

    SyntheticGame game;
};

// Whether a build of the map wanted finished, with follow saying so.
bool finished(MatchMaps& maps) {
    constexpr int MOST_WAITS = 30'000;
    for (int wait = 0; wait < MOST_WAITS; ++wait) {
        if (maps.follow()) {
            return true;
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    FAIL("the map wasn't built in 30 seconds");
    return false;
}

}  // namespace

TEST_CASE("the map wanted is built while the frames go on, and kept", "[app]") {
    const Folder folder;
    MatchMaps maps;
    CHECK_FALSE(maps.follow());
    maps.want(wh::game::seeded_map(SEED), folder.root());
    CHECK(maps.built() == nullptr);

    REQUIRE(finished(maps));
    const auto* built = maps.built();
    REQUIRE(built != nullptr);
    CHECK(*built == wh::game::build_match_map(wh::game::seeded_map(SEED), folder.root()));

    // Wanted again, it is there: nothing is built.
    maps.want(wh::game::seeded_map(SEED), folder.root());
    CHECK(maps.built() == built);
    CHECK_FALSE(maps.follow());
}

TEST_CASE("only the map wanted last is given when its build finishes", "[app]") {
    const Folder folder;
    MatchMaps maps;
    maps.want(wh::game::seeded_map(SEED), folder.root());
    maps.want(wh::game::seeded_map(OTHER_SEED), folder.root());

    // The first build finishes, and the one wanted then.
    REQUIRE(finished(maps));
    const auto* built = maps.built();
    REQUIRE(built != nullptr);
    CHECK(*built == wh::game::build_match_map(wh::game::seeded_map(OTHER_SEED), folder.root()));
}

TEST_CASE("the map kept stays built while others are built beside it", "[app]") {
    const Folder folder;
    constexpr std::uint32_t THIRD_SEED = 0x0F0F'0F0F;
    const auto match = wh::game::seeded_map(SEED);
    MatchMaps maps;
    maps.want(match, folder.root());
    REQUIRE(finished(maps));
    const auto* match_built = maps.built();
    CHECK(maps.kept() == nullptr);

    // Two maps built while the match's is kept: it is still there.
    maps.want(wh::game::seeded_map(OTHER_SEED), folder.root(), match);
    CHECK(maps.kept() == match_built);
    REQUIRE(finished(maps));
    maps.want(wh::game::seeded_map(THIRD_SEED), folder.root(), match);
    REQUIRE(finished(maps));
    CHECK(maps.built() != nullptr);
    maps.want(match, folder.root());
    CHECK(maps.built() != nullptr);
    CHECK(*maps.built() == wh::game::build_match_map(match, folder.root()));
    CHECK_FALSE(maps.follow());

    // Kept no more, it goes as the next map is built.
    maps.want(wh::game::seeded_map(OTHER_SEED), folder.root());
    REQUIRE(finished(maps));
    maps.want(match, folder.root());
    CHECK(maps.built() == nullptr);
}

TEST_CASE("a map with no themes to build it on says why", "[app]") {
    const TempFolder empty("wh-app-core-match-map");
    MatchMaps maps;
    maps.want(wh::game::seeded_map(SEED), empty.root());
    REQUIRE(finished(maps));
    REQUIRE(maps.built() != nullptr);
    CHECK_FALSE(maps.built()->has_value());

    // On another folder the same seed is built again.
    const Folder folder;
    maps.want(wh::game::seeded_map(SEED), folder.root());
    CHECK(maps.built() == nullptr);
    REQUIRE(finished(maps));
    CHECK(maps.built()->has_value());
}
