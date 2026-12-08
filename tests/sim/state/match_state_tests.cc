// SPDX-License-Identifier: GPL-3.0-or-later
// The match state's values outside the stream: the spawn keys and the
// placement generator travel with the state but never into WA.exe's records.
#include <wh/sim/state/match_state.hh>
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

TEST_CASE("the placement generator stays out of the stream", "[match state]") {
    TestMatch match({1, 1});
    const StateImage without = write_state(match.state);
    match.state.transient.placement_random = wh::math::Lcg(0x12345678);
    CHECK(write_state(match.state) == without);
    const MatchState moved = std::move(match.state);
    CHECK(moved.transient.placement_random.state() == 0x12345678u);
}
