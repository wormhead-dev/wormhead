// SPDX-License-Identifier: GPL-3.0-or-later
// The match state's values outside the stream: the spawn keys and the
// placement generator travel with the state but never into WA.exe's records.
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::sim::testing::TestMatch;

TEST_CASE("the spawn keys survive a copy and stay out of the stream", "[match state]") {
    TestMatch match({2, 1});
    const StateImage without = write_state(match.state);
    match.state.spawn_keys.entries = {{.key = (100 << 16) | 200, .weight = 3}, {.key = (40 << 16) | 7, .weight = 1}};
    CHECK(match.state.spawn_keys.entries.size() <= SPAWN_KEY_CAPACITY);

    const MatchState copy = match.state;
    CHECK(copy.spawn_keys == match.state.spawn_keys);
    CHECK(copy.spawn_keys.entries[0] == SpawnKey{.key = (100 << 16) | 200, .weight = 3});
    CHECK_FALSE(copy.spawn_keys.entries[0] == copy.spawn_keys.entries[1]);

    // Written without them, and read back without them.
    const StateImage with = write_state(match.state);
    CHECK(with == without);
    const auto read = read_state(with, match.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->spawn_keys == SpawnKeys{});
}

TEST_CASE("the deviations taken are noted once each, outside the stream", "[match state]") {
    TestMatch match({1, 1});
    const StateImage without = write_state(match.state);
    match.state.deviations.note(Deviation::BUNGEE_NEVER_RELEASED);
    match.state.deviations.note(Deviation::STRIKE_NEVER_FALLS);
    match.state.deviations.note(Deviation::BUNGEE_NEVER_RELEASED);
    CHECK(match.state.deviations.taken == std::vector{Deviation::BUNGEE_NEVER_RELEASED, Deviation::STRIKE_NEVER_FALLS});
    CHECK(write_state(match.state) == without);
    const auto read = read_state(without, match.state.settings);
    REQUIRE(read.has_value());
    CHECK(read->deviations == Deviations{});
}

TEST_CASE("the WORMHEAD rules survive a copy and stay out of the stream", "[match state]") {
    TestMatch match({2, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    CHECK_FALSE(match.state.wormhead_rules.has_value());
    const StateImage without = write_state(match.state);
    const std::uint32_t without_checksum = match_checksum(match.state);
    const WormheadRules rules{
        .game_mode = WormheadGameMode::RACE,
        .turn_mode = WormheadTurnMode::SIMULTANEOUS,
        .turn_end = WormheadTurnEndPolicy::IMMEDIATE,
        .ghost_worms = true,
        .community = {.crate_before_attack = WormheadCrateBeforeAttack::HEALTH,
                      .require_attack_from_rope = true,
                      .attack_target = WormheadAttackTargetRule::NOT_LAST},
        .map = {.spawn_zone = WormheadMapRegion{.left = 1, .top = 2, .right = 3, .bottom = 4},
                .finish_zone = WormheadMapRegion{.left = 5, .top = 6, .right = 7, .bottom = 8}},
        .fog_of_war = WormheadFogOfWarRule{.radius = 12, .cell_size = 4, .line_of_sight = false},
        .rising_water = WormheadRisingWaterRule{.first_turn = 2, .interval = 3, .rise_pixels = 4}};
    match.state.wormhead_rules = rules;

    const MatchState copy = match.state;
    REQUIRE(copy.wormhead_rules.has_value());
    CHECK(copy.wormhead_rules.value() == rules);
    CHECK(copy.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(copy.settings.rules().wormhead());
    CHECK(match_checksum(copy) == match_checksum(match.state));
    CHECK(match_checksum(match.state) != without_checksum);

    // Written without them, and read back without them under WORMHEAD logic.
    const StateImage with = write_state(match.state);
    CHECK(with == without);
    const auto read = read_state(with, match.state.settings);
    REQUIRE(read.has_value());
    CHECK_FALSE(read->wormhead_rules.has_value());
    CHECK(read->settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(read->settings.rules().wormhead());
}

TEST_CASE("a match plays by WORMHEAD's rules with one of them, under WORMHEAD's logic version", "[match state]") {
    TestMatch match({1, 1});
    CHECK_FALSE(plays_wormhead_rules(match.state));
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    CHECK_FALSE(plays_wormhead_rules(match.state));
    match.state.wormhead_rules = WormheadRules{};
    CHECK_FALSE(plays_wormhead_rules(match.state));
    match.state.wormhead_rules = WormheadRules{.turn_end = WormheadTurnEndPolicy::IMMEDIATE};
    CHECK(plays_wormhead_rules(match.state));
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION - 1;
    CHECK_FALSE(plays_wormhead_rules(match.state));
}

TEST_CASE("the placement generator stays out of the stream", "[match state]") {
    TestMatch match({1, 1});
    const StateImage without = write_state(match.state);
    match.state.transient.placement_random = wh::math::Lcg(0x12345678);
    CHECK(write_state(match.state) == without);
    const MatchState moved = std::move(match.state);
    CHECK(moved.transient.placement_random.state() == 0x12345678u);
}
