// SPDX-License-Identifier: GPL-3.0-or-later
// What the engine keeps of the match for a turn's instant replay, on the start
// of a match set up from a game folder the test writes: what the original game
// keeps, or all of the match by WORMHEAD's own rules. The replay itself is in
// live_match_tests.cc.
#include <wh/match_engine/turn_snapshot.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <initializer_list>

using namespace wh;
using match_engine::TurnSnapshot;
using wh::testing::SyntheticMatch;

TEST_CASE("with no snapshot taken the match stays as it is", "[turn-snapshot]") {
    const SyntheticMatch start;
    sim::MatchState& match = start.built->state;
    match.data.frame.frame = 40;
    TurnSnapshot snapshot;
    CHECK_FALSE(snapshot.taken());
    CHECK_FALSE(snapshot.put_back(match));
    CHECK(match.data.frame.frame == 40u);
}

TEST_CASE("a match goes back to its last snapshot as often as it is asked", "[turn-snapshot]") {
    const bool by_wormhead_rules = GENERATE(false, true);
    CAPTURE(by_wormhead_rules);
    const SyntheticMatch start;
    sim::MatchState& match = start.built->state;
    if (by_wormhead_rules) {
        match.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
        match.wormhead_rules = sim::WormheadRules{.turn_end = sim::WormheadTurnEndPolicy::IMMEDIATE};
    }

    TurnSnapshot snapshot;
    snapshot.take(match);
    CHECK(snapshot.taken());
    CHECK(match.terrain_undo == sim::TerrainUndo{.armed = true});
    match.data.frame.frame = 200;
    match.landscape.clip_right = 77;
    match.transient.lines.head = 3;
    match.transient.lose_control_timer = 7;
    snapshot.take(match);

    for (const std::int32_t timer : {12, 5}) {
        match.data.frame.frame = 300;
        match.landscape.clip_right = 90;
        match.transient.lines.head = 5;
        match.transient.lose_control_timer = timer;
        match.terrain_undo.used = 40;
        CHECK(snapshot.put_back(match));
        CHECK(match.data.frame.frame == 200u);
        CHECK(match.landscape.clip_right == 77);
        CHECK(match.transient.lines.head == 3);
        CHECK(match.terrain_undo == sim::TerrainUndo{.armed = true});
        // The original game leaves this one as the turn did.
        CHECK(match.transient.lose_control_timer == (by_wormhead_rules ? 7 : timer));
    }
}
