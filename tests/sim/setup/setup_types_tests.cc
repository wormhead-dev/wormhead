// SPDX-License-Identifier: GPL-3.0-or-later
// The match setup's input types (include/wh/sim/setup/): their defaults
// and their equality, which the setup's tests and tools compare with.
#include <wh/sim/setup/alliance_choice.hh>
#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/game_data.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/land_facts.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/player_choice.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_blocker.hh>
#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/setup/team_choice.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <memory>
#include <variant>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;

TEST_CASE("a host has WA.exe's defaults: no emulation, not from WormNET, a display", "[setup]") {
    const HostSwitches host;
    CHECK(host.rubberworm_emulation == 1u);
    CHECK(host.px_bug_emulation == 0);
    CHECK_FALSE(host.from_wormnet);
    CHECK(host.has_display);
    HostSwitches other = host;
    CHECK(other == host);
    other.px_bug_emulation = 1;
    CHECK_FALSE(other == host);
}

TEST_CASE("a player and a team compare by every field", "[setup]") {
    PlayerChoice player;
    CHECK(player == PlayerChoice{});
    player.info = {1, 2, 3};
    CHECK_FALSE(player == PlayerChoice{});

    const TeamChoice team;
    CHECK(team.worm_count == 1);
    CHECK(team.gravestone == -1);
    CHECK(std::holds_alternative<std::array<std::uint8_t, 17>>(team.name));
    TeamChoice other = team;
    CHECK(other == team);
    other.worm_names[7] = std::vector<std::uint8_t>{'B', 'o', 'b'};
    CHECK_FALSE(other == team);
    other = team;
    other.grave_pixels[0x2FF] = 1;
    CHECK_FALSE(other == team);
}

TEST_CASE("an alliance order compares by its entries", "[setup]") {
    AllianceChoice alliances;
    CHECK(alliances.mode == 0);
    CHECK(alliances == AllianceChoice{});
    alliances.entries.push_back({.first_team = 1, .stocked_weapons = std::nullopt});
    CHECK_FALSE(alliances == AllianceChoice{});
    AllianceChoice::Entry entry{.first_team = 1, .stocked_weapons = std::nullopt};
    CHECK(entry == alliances.entries[0]);
    entry.stocked_weapons.emplace();
    CHECK_FALSE(entry == alliances.entries[0]);
}

TEST_CASE("a request starts as a recording to play, with no build", "[setup]") {
    const MatchRequest request;
    CHECK(request.plays_recording);
    CHECK(request.build == -1);
    CHECK(request.builtin_scheme == -1);
    CHECK(request.host == HostSwitches{});
    MatchRequest other = request;
    CHECK(other == request);
    other.teams[5].emplace();
    CHECK_FALSE(other == request);
    other = request;
    other.history.push_back({.time = 1, .kind = 2});
    CHECK_FALSE(other == request);
    CHECK(MatchRequest::HistoryEntry{.time = 1, .kind = 2} == other.history[0]);
    other = request;
    other.map.name = {'m'};
    CHECK_FALSE(other == request);
    CHECK_FALSE(other.map == MatchRequest::MapRequest{});
}

TEST_CASE("land facts and game data compare by what the simulation reads", "[setup]") {
    LandFacts land;
    CHECK(land == LandFacts{});
    land.spawn_points.push_back({.x = 1, .y = 2});
    CHECK_FALSE(land == LandFacts{});
    CHECK(land.spawn_points[0] == LandFacts::SpawnPoint{.x = 1, .y = 2});
    land.spawn_points.clear();
    land.collision.width = 8;
    CHECK_FALSE(land == LandFacts{});

    GameData data;
    CHECK(data == GameData{});
    data.shapes[41] = CollisionShape{};
    CHECK_FALSE(data == GameData{});
}

TEST_CASE("a stop names its blocker, and the pre-match state compares whole", "[setup]") {
    const SetupStop stop;
    CHECK(stop.blocker == SetupBlocker::UNPORTED);
    CHECK(stop.detail.empty());
    CHECK(stop == SetupStop{});
    CHECK_FALSE(stop == SetupStop{.blocker = SetupBlocker::COMPUTER_TEAM, .detail = {}});

    // On the heap: a settings block is 56 KB.
    const auto empty = std::make_unique<PreMatch>();
    const auto match = std::make_unique<PreMatch>();
    CHECK(*match == *empty);
    match->rolling_seed = 1;
    CHECK_FALSE(*match == *empty);
    *match = *empty;
    match->settings.peers = 2;
    CHECK_FALSE(*match == *empty);
    *match = *empty;
    match->scheme[401] = 1;
    CHECK_FALSE(*match == *empty);

    const auto built = std::make_unique<BuiltMatch>();
    built->settings.logic_version = 500;
    CHECK(built->settings.logic_version == 500);
    CHECK(built->state.spawn_keys.entries.empty());
}
