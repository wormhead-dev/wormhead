// SPDX-License-Identifier: GPL-3.0-or-later
// The game manager as the match setup builds it (manager/manager_construct.hh),
// where the recordings (logic versions 400 and 500) do not reach.
#include <manager/manager_construct.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

setup::BuiltMatch before_tree() { return wh::testing::synthetic_before_tree({.worms_per_team = 4}); }

}  // namespace

TEST_CASE("the settle thresholds are fixed before logic version 486 and follow the gravity from it", "[manager]") {
    setup::BuiltMatch built = before_tree();
    MatchState& match = built.state;
    match.world.water.gravity = 0x3D70;
    built.settings.max_wind = -100;

    built.settings.logic_version = 485;
    init_settle_thresholds(match, built.settings);
    CHECK(match.world.settling.damp_below == Fixed::from_raw(0x6666));
    CHECK(match.world.settling.gravity_threshold == Fixed::from_raw(0x6666));
    CHECK(match.world.settling.settle_below == Fixed::from_raw(0x6666));

    // From 486 to 495 the wind sets the damping: |-100| << 16 / 250.
    built.settings.logic_version = 490;
    init_settle_thresholds(match, built.settings);
    CHECK(match.world.settling.damp_below == Fixed::from_raw(100 * 0x10000 / 250));
    CHECK(match.world.settling.gravity_threshold == Fixed::from_raw((5 * 0x3D70 + 2) / 3));
    CHECK(match.world.settling.settle_below == Fixed::from_raw(100 * 0x10000 / 250));

    built.settings.logic_version = 496;
    init_settle_thresholds(match, built.settings);
    CHECK(match.world.settling.damp_below == Fixed::from_raw(0x6666));
    CHECK(match.world.settling.settle_below == Fixed::from_raw((5 * 0x3D70 + 2) / 3));
}

TEST_CASE("before logic version 22 each alliance's cursor is its opening team plus one", "[manager]") {
    setup::BuiltMatch built = before_tree();
    built.settings.logic_version = 21;
    built.settings.alliances[0].opening_team = 3;
    built.settings.alliances[1].opening_team = -1;
    const ObjectId manager = construct_manager_base(built.state, built.settings);
    construct_manager(built.state, manager, built.settings);
    const TurnCursors& cursors = built.state.objects.get<Manager>(manager).turn.cursors;
    CHECK(cursors.teams[0] == 4u);
    CHECK(cursors.teams[1] == 0u);
}

TEST_CASE("an alliance whose opening team is past its teams starts after the roster", "[manager]") {
    setup::BuiltMatch built = before_tree();
    built.settings.alliances[0].opening_team = 5;
    const ObjectId manager = construct_manager_base(built.state, built.settings);
    construct_manager(built.state, manager, built.settings);
    CHECK(built.state.objects.get<Manager>(manager).turn.cursors.teams[0] ==
          static_cast<std::uint32_t>(built.settings.team_count) + 1);
}

TEST_CASE("a round without a time limit is a turn from sudden death unless the scheme says otherwise", "[manager]") {
    setup::BuiltMatch built = before_tree();
    built.settings.round_seconds = 0;
    const ObjectId manager = construct_manager_base(built.state, built.settings);
    construct_manager(built.state, manager, built.settings);
    CHECK(built.state.objects.get<Manager>(manager).turn.sudden_death_turns == 1u);

    setup::BuiltMatch other = before_tree();
    other.settings.round_seconds = 0;
    other.settings.no_team_draw_after_delay = 1;
    const ObjectId root = construct_manager_base(other.state, other.settings);
    construct_manager(other.state, root, other.settings);
    CHECK(other.state.objects.get<Manager>(root).turn.sudden_death_turns == 0u);
}

TEST_CASE("only a team still in the match keeps the manager waiting for its worms", "[manager]") {
    setup::BuiltMatch built = before_tree();
    TeamRegion& teams = built.state.data.teams;
    for (TeamRecord& team : teams.teams) {
        for (WormRecord& worm : team.worms) {
            worm.control_state = WormState::IDLE;
        }
    }

    teams.teams[0].worms[2].control_state = WormState::AWAITING_SPAWN;
    teams.teams[0].eliminated = 1;
    const ObjectId manager = construct_manager_base(built.state, built.settings);
    construct_manager(built.state, manager, built.settings);
    CHECK(built.state.objects.get<Manager>(manager).turn.cursors.placing_worms == 0u);

    teams.teams[0].eliminated = 0;
    construct_manager(built.state, manager, built.settings);
    CHECK(built.state.objects.get<Manager>(manager).turn.cursors.placing_worms == 1u);
    CHECK(teams.worm_awaiting_spawn == 1u);
}
