// SPDX-License-Identifier: GPL-3.0-or-later
// Skip Go, Surrender and the utilities (worm_tools.cc): the worm's shot ends the
// turn, gives up the match or sets a team flag.
#include <worms/worm.hh>
#include <worms/worm_tools.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestMatch;

namespace {

// Two teams of one worm, the first's turn running.
TestMatch turn_of_team_1() {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.team(1).block.has_turn = 1;
    return match;
}

template <typename F>
void as_worm(TestMatch& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

}  // namespace

TEST_CASE("Skip Go ends the turn and counts seven seconds more of the worm's turns", "[tools]") {
    TestMatch match = turn_of_team_1();
    match.record(1, 1).turn_seconds = 30;
    as_worm(match, [](Worm& worm, MatchDelivery& delivery) { skip_go(worm, delivery); });
    CHECK(match.manager().turn.team == 0u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.record(1, 1).turn_seconds == 37);
}

TEST_CASE("Skip Go stands the worm under rules below 2, or from 5 on a parachute or, below 8, a jet pack", "[tools]") {
    struct Case {
        std::uint8_t rules;
        WormState state;
        bool stands;
    };

    for (const Case test :
         {Case{0, WormState::FIRING, true}, Case{1, WormState::FIRING, true}, Case{2, WormState::FIRING, false},
          Case{4, WormState::PARACHUTE, false}, Case{5, WormState::PARACHUTE, true}, Case{5, WormState::FIRING, false},
          Case{7, WormState::JET_PACK, true}, Case{8, WormState::JET_PACK, false},
          Case{8, WormState::PARACHUTE, true}}) {
        CAPTURE(test.rules, test.state);
        // Between turns, so that no turn's end moves the worm.
        TestMatch match({1, 1});
        match.state.setup.control_rules = test.rules;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(test.state);
        as_worm(match, [](Worm& skipper, MatchDelivery& delivery) { skip_go(skipper, delivery); });
        CHECK((state_of(worm) == WormState::IDLE) == test.stands);
    }
}

TEST_CASE("Surrender gives up the match and, on the team's turn, ends it", "[tools]") {
    TestMatch match = turn_of_team_1();
    as_worm(match, [](const Worm& worm, MatchDelivery& delivery) { surrender(worm, delivery); });
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    CHECK(match.manager().turn.turn_end_phase == 1u);
}

TEST_CASE("a utility sets its bit in the team's flags; from logic version 29 a second use clears it", "[tools]") {
    for (const std::int32_t version : {29, 28}) {
        CAPTURE(version);
        TestMatch match = turn_of_team_1();
        match.state.settings.logic_version = version;
        WeaponDef utility{};
        utility.parameter = 4;
        std::uint32_t& flags = match.state.data.teams.teams[0].flags;
        flags = 1;
        use_utility(match.worm(1, 1), utility, match.state);
        CHECK(flags == 0x11u);
        use_utility(match.worm(1, 1), utility, match.state);
        CHECK(flags == (version >= 29 ? 1u : 0x11u));
    }
}
