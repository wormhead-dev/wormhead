// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::teams_seen: which teams the local player's machine
// shows, and the allied colours another player owns.
#include <wh/renderer/match_view/teams/teams_seen.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace sim = wh::sim;

struct Team {
    std::int8_t player;
    std::uint8_t colour;
};

// The local player 0 owns team 1 (colour 2); player 1 owns teams 2 (colour
// 2, an ally's), 3 (colour 3) and 5 (colour 2 again); team 4 has no player.
std::unique_ptr<sim::SettingsBlock> settings() {
    auto block = std::make_unique<sim::SettingsBlock>();
    const std::array<Team, 5> teams{{{0, 2}, {1, 2}, {1, 3}, {-1, 4}, {1, 2}}};
    block->team_count = static_cast<std::uint8_t>(teams.size());

    for (std::size_t at = 0; at < teams.size(); ++at) {
        block->roster.at(at).player = teams.at(at).player;
        block->roster.at(at).speech_bank = teams.at(at).colour;
    }

    block->participant_count = 2;
    block->local_player = 0;
    block->logic_version = 131;
    return block;
}

}  // namespace

TEST_CASE("from logic version 131 a team is seen by its colour; the allied colours listed once", "[teams-seen]") {
    const auto block = settings();
    const wh::renderer::match_view::TeamsSeen result = wh::renderer::match_view::teams_seen(*block);
    CHECK(result.seen == std::array<bool, 7>{false, true, true, false, false, true, false});
    CHECK(result.allied_markers == std::vector<std::int32_t>{0x12});
}

TEST_CASE("before logic version 131 a team is seen by its owner's whole mask", "[teams-seen]") {
    const auto block = settings();
    block->logic_version = 130;
    CHECK(wh::renderer::match_view::teams_seen(*block).seen ==
          std::array<bool, 7>{false, true, true, true, false, true, false});
}

TEST_CASE("without participants or while a recording plays, every team with a player is seen", "[teams-seen]") {
    auto block = settings();
    block->participant_count = 0;
    wh::renderer::match_view::TeamsSeen result = wh::renderer::match_view::teams_seen(*block);
    CHECK(result.seen == std::array<bool, 7>{false, true, true, true, false, true, false});
    CHECK(result.allied_markers.empty());  // no masks: nobody is allied
    block = settings();
    block->plays_recording = 1;
    result = wh::renderer::match_view::teams_seen(*block);
    CHECK(result.seen == std::array<bool, 7>{false, true, true, true, true, true, false});
}
