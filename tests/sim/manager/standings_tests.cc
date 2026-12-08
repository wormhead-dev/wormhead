// SPDX-License-Identifier: GPL-3.0-or-later
// The team panel: its alliances and teams sorted by health, the swaps and
// drops it animates, and the health bars its frame moves.
#include <manager/standings.hh>

#include <support/match_checks.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>

using namespace wh::sim;
using wh::sim::testing::noted;

namespace {

// Gives a team (from 1) worms with this much health each.
void give_worms(MatchState& state, std::size_t team, std::initializer_list<std::int32_t> health) {
    TeamRecord& record = state.data.teams.teams[team - 1];
    record.worm_count = static_cast<std::int32_t>(health.size());
    std::size_t slot = 0;

    for (const std::int32_t value : health) {
        record.worms[slot++].health = value;
    }
}

// A match whose roster puts one team in each of these alliances, every
// team with a worm of 100 health, and its panel built.
MatchState panel_match(std::initializer_list<std::int8_t> alliances) {
    MatchState state{};
    state.settings.logic_version = 400;
    state.settings.team_count = static_cast<std::uint8_t>(alliances.size());
    std::size_t team = 0;

    for (const std::int8_t alliance : alliances) {
        state.settings.roster[team].alliance = alliance;
        give_worms(state, team + 1, {100});
        ++team;
    }

    build_standings(state);
    return state;
}

}  // namespace

TEST_CASE("the panel lists the alliances as the roster first names them, each with its teams", "[panel]") {
    MatchState state{};
    state.settings.team_count = 4;

    for (const auto& [team, alliance] : {std::pair{0, 2}, std::pair{1, 0}, std::pair{2, 2}, std::pair{3, 1}}) {
        state.settings.roster[static_cast<std::size_t>(team)].alliance = static_cast<std::int8_t>(alliance);
    }

    state.data.random.health_bar_shown[4] = 7;
    build_standings(state);
    const Standings& panel = state.transient.standings;
    CHECK(panel.alliances.count == 3);
    CHECK(panel.alliances.entries == std::array<std::int32_t, 6>{0, 1, 2, 0, 0, 0});
    CHECK(panel.alliance_of == std::array<std::int32_t, 6>{2, 0, 1, 0, 0, 0});
    CHECK(panel.teams[0].count == 2);
    CHECK(panel.teams[0].entries == std::array<std::int32_t, 6>{1, 3, 0, 0, 0, 0});
    CHECK(panel.teams[1].count == 1);
    CHECK(panel.teams[1].entries[0] == 2);
    CHECK(panel.teams[2].count == 1);
    CHECK(panel.teams[2].entries[0] == 4);

    // Every list built lands its falling entries at once, with nothing
    // moving yet; the lists of no alliance stay empty.
    for (const StandingsList* list : {&panel.alliances, panel.teams.data(), &panel.teams[1], &panel.teams[2]}) {
        CHECK(list->skip_bounce == 1);
        CHECK(list->swap_index == -1);
        CHECK(list->drop_index == -1);
        CHECK(list->drop_state == DropState::NONE);
    }

    CHECK(panel.teams[3] == StandingsList{});
    // The roster's teams start with full bars; the others are left alone.
    const RandomBlock& random = state.data.random;

    for (std::size_t team = 0; team < 4; ++team) {
        CHECK(random.health_bar_shown[team] == 0x10000);
        CHECK(random.health_bar_target[team] == 0x10000);
    }

    CHECK(random.health_bar_shown[4] == 7);
    CHECK(random.health_bar_target[4] == 0);
}

TEST_CASE("a roster of more than six teams builds a panel of six, and a rebuild starts afresh", "[panel]") {
    MatchState state{};
    state.settings.team_count = 9;
    state.transient.standings.alliances.swap_index = 0;
    state.transient.standings.teams[0].drop_state = DropState::BOUNCING;
    build_standings(state);
    const Standings& panel = state.transient.standings;
    CHECK(panel.alliances.count == 1);
    CHECK(panel.alliances.swap_index == -1);
    CHECK(panel.teams[0].count == 6);
    CHECK(panel.teams[0].entries == std::array<std::int32_t, 6>{1, 2, 3, 4, 5, 6});
    CHECK(panel.teams[0].drop_state == DropState::NONE);
}

TEST_CASE("the panel's first team is the top team of its top alliance", "[panel]") {
    const MatchState empty{};
    CHECK(standings_leader(empty) == 0);
    MatchState state = panel_match({1, 0, 1});
    CHECK(standings_leader(state) == 1);
    state.transient.standings.alliances.entries[0] = 1;
    state.transient.standings.alliances.entries[1] = 0;
    CHECK(standings_leader(state) == 2);
    // An alliance whose teams have all left its list has none.
    state.transient.standings.teams[1].count = 0;
    CHECK(standings_leader(state) == 0);
}

TEST_CASE("a healthier team below another in its alliance swaps up, over seventeen frames", "[panel]") {
    MatchState state = panel_match({0, 0});
    give_worms(state, 1, {40});
    give_worms(state, 2, {60, 10});
    const StandingsList& teams = state.transient.standings.teams[0];
    CHECK(standings_need_reorder(state));
    CHECK(standings_begin_reorder(state));
    CHECK(teams.swap_index == 0);
    CHECK(teams.swap_progress == 0);
    // A swap under way reports itself until it is done.
    CHECK(standings_begin_reorder(state));

    // 0xF5C a frame passes 1.0 on the seventeenth.
    for (int frame = 0; frame < 16; ++frame) {
        tick_standings(state);
    }

    CHECK(teams.swap_index == 0);
    CHECK(teams.entries[0] == 1);
    tick_standings(state);
    CHECK(teams.swap_index == -1);
    CHECK(teams.swap_progress == 0);
    CHECK(teams.entries[0] == 2);
    CHECK(teams.entries[1] == 1);
    CHECK_FALSE(standings_need_reorder(state));
    CHECK_FALSE(standings_begin_reorder(state));
}

TEST_CASE("alliances sort by the sum of their teams' health", "[panel]") {
    MatchState state = panel_match({0, 1});
    give_worms(state, 1, {10});
    give_worms(state, 2, {90});
    CHECK(standings_need_reorder(state));
    CHECK(standings_begin_reorder(state));
    const Standings& panel = state.transient.standings;
    CHECK(panel.alliances.swap_index == 0);
    CHECK(panel.teams[0].swap_index == -1);
    CHECK(panel.teams[1].swap_index == -1);

    for (int frame = 0; frame < 17; ++frame) {
        tick_standings(state);
    }

    CHECK(panel.alliances.entries[0] == 1);
    CHECK(standings_leader(state) == 2);
}

TEST_CASE("the newer rule weighs health eight times over, which can reorder alliances", "[panel]") {
    // Two teams of 5 against one of 11: 6 + 6 against 12 is no reason to
    // swap, 41 + 41 against 89 is.
    MatchState state = panel_match({0, 0, 1});
    give_worms(state, 1, {5});
    give_worms(state, 2, {5});
    give_worms(state, 3, {11});
    CHECK_FALSE(standings_need_reorder(state));
    state.setup.standings_weigh_health = 1;
    CHECK(standings_need_reorder(state));
}

TEST_CASE("beaten teams sort below passive ones, and passive ones below the rest", "[panel]") {
    MatchState state = panel_match({0, 0});
    give_worms(state, 2, {1});
    // A passive team counts 1, whatever its health.
    state.settings.roster[0].passive = 1;
    CHECK(standings_need_reorder(state));
    // A beaten one counts 0: out, without worms, or with no health left.
    state.settings.roster[1].passive = 1;
    CHECK_FALSE(standings_need_reorder(state));
    state.data.teams.teams[0].eliminated = 1;
    CHECK(standings_need_reorder(state));
    state.data.teams.teams[0].eliminated = 0;
    state.data.teams.teams[0].worm_count = 0;
    CHECK(standings_need_reorder(state));
    give_worms(state, 1, {0, 0});
    CHECK(standings_need_reorder(state));
    // Two beaten teams are in order.
    state.data.teams.teams[1].eliminated = 1;
    CHECK_FALSE(standings_need_reorder(state));
}

TEST_CASE("a team list whose bottom team is falling swaps nothing, nor does its alliance list", "[panel]") {
    // Alliance 0's teams are out of order but its bottom team falls;
    // the alliances themselves, 62 against 6, are in order.
    MatchState state = panel_match({0, 0, 1});
    give_worms(state, 1, {10});
    give_worms(state, 2, {50});
    give_worms(state, 3, {5});
    Standings& panel = state.transient.standings;
    panel.teams[0].drop_state = DropState::FALLING;
    CHECK(standings_need_reorder(state));
    CHECK_FALSE(standings_begin_reorder(state));
    CHECK(panel.teams[0].swap_index == -1);
    CHECK(panel.alliances.swap_index == -1);
}

TEST_CASE("a beaten team at the bottom of its alliance starts to fall and its reaction is queued", "[panel]") {
    MatchState state = panel_match({0, 0});
    state.data.teams.teams[1].eliminated = 1;
    const StandingsList& teams = state.transient.standings.teams[0];
    CHECK(standings_need_drop(state));
    CHECK(standings_begin_drop(state));
    CHECK(teams.drop_state == DropState::FALLING);
    CHECK(teams.drop_index == 1);
    CHECK(teams.drop_progress == 0);
    CHECK(teams.drop_velocity == 0);
    CHECK(state.transient.queued_team_reaction == 2);
    // A fall under way reports itself without starting again.
    state.transient.queued_team_reaction = 0;
    CHECK(standings_begin_drop(state));
    CHECK(state.transient.queued_team_reaction == 0);

    // Falling at 0x20C a frame more each frame, it lands on the sixteenth,
    // then falls again from the top of its bounce.
    for (int frame = 0; frame < 15; ++frame) {
        tick_standings(state);
    }

    CHECK(teams.drop_state == DropState::FALLING);
    tick_standings(state);
    CHECK(teams.drop_state == DropState::BOUNCING);
    CHECK(teams.drop_progress == 0);
    CHECK(teams.drop_velocity == 0);

    for (int frame = 0; frame < 15; ++frame) {
        tick_standings(state);
    }

    CHECK(teams.drop_state == DropState::BOUNCING);
    // A built list does not bounce: the team leaves at its landing.
    tick_standings(state);
    CHECK(teams.drop_state == DropState::NONE);
    CHECK(teams.count == 1);
    CHECK(teams.entries[0] == 1);
    CHECK(teams.entries[1] == 0);
    CHECK_FALSE(standings_need_drop(state));
    CHECK_FALSE(standings_begin_drop(state));
}

TEST_CASE("with bouncing on, a landed entry bounces back until it lands slowly", "[panel]") {
    MatchState state = panel_match({0, 0});
    StandingsList& teams = state.transient.standings.teams[0];
    teams.skip_bounce = 0;
    teams.drop_state = DropState::BOUNCING;
    teams.drop_index = 1;
    teams.drop_progress = 0xFFFF;
    teams.drop_velocity = 0x1000;
    tick_standings(state);
    // Landing at 0x120C a frame, three quarters of it back up.
    CHECK(teams.drop_velocity == -3465);
    CHECK(teams.drop_progress == 0x10000);
    CHECK(teams.drop_state == DropState::BOUNCING);
    CHECK(teams.count == 2);
    // On the way up it has not landed.
    tick_standings(state);
    CHECK(teams.drop_velocity == -3465 + 0x20C);
    CHECK(teams.drop_progress == 0x10000 - 3465 + 0x20C);
    CHECK(teams.drop_state == DropState::BOUNCING);
    // Landing slower than 0x28F, rounded toward zero, it leaves the list.
    teams.drop_progress = 0xFFFF;
    teams.drop_velocity = 0;
    tick_standings(state);
    CHECK(teams.drop_velocity == -393);
    CHECK(teams.drop_state == DropState::NONE);
    CHECK(teams.count == 1);
    CHECK(teams.entries[1] == 0);
}

TEST_CASE("an alliance that lands bounces back without a sound", "[panel]") {
    MatchState state = panel_match({0, 1});
    StandingsList& alliances = state.transient.standings.alliances;
    alliances.skip_bounce = 0;
    alliances.drop_state = DropState::BOUNCING;
    alliances.drop_index = 1;
    alliances.drop_progress = 0xFFFF;
    alliances.drop_velocity = 0x1000;
    CHECK(tick_standings(state) == 0);
    CHECK(alliances.drop_velocity == -3465);
    CHECK(alliances.drop_progress == 0x10000);
    CHECK(alliances.drop_state == DropState::BOUNCING);
}

TEST_CASE("an entry leaving the list closes the gap; an index outside the list removes nothing", "[panel]") {
    MatchState state = panel_match({0, 0, 0});
    StandingsList& teams = state.transient.standings.teams[0];
    const auto land = [&](std::int32_t index) {
        teams.drop_state = DropState::BOUNCING;
        teams.drop_index = index;
        teams.drop_progress = 0xFFFF;
        teams.drop_velocity = 0;
        tick_standings(state);
    };
    land(0);
    CHECK(teams.count == 2);
    CHECK(teams.entries == std::array<std::int32_t, 6>{2, 3, 0, 0, 0, 0});
    CHECK(teams.drop_state == DropState::NONE);
    land(5);
    CHECK(teams.count == 2);
    CHECK(teams.drop_state == DropState::NONE);
    land(-1);
    CHECK(teams.count == 2);
    CHECK(teams.entries == std::array<std::int32_t, 6>{2, 3, 0, 0, 0, 0});
}

TEST_CASE("an alliance whose teams have all left falls from the alliance list, with no reaction", "[panel]") {
    MatchState state = panel_match({0, 1});
    state.data.teams.teams[1].eliminated = 1;
    StandingsList& gone = state.transient.standings.teams[1];
    gone.count = 0;
    gone.entries[0] = 0;
    CHECK(standings_need_drop(state));
    CHECK(standings_begin_drop(state));
    const StandingsList& alliances = state.transient.standings.alliances;
    CHECK(alliances.drop_state == DropState::FALLING);
    CHECK(alliances.drop_index == 1);
    CHECK(state.transient.queued_team_reaction == 0);
}

TEST_CASE("a list with a swap under way starts no fall", "[panel]") {
    MatchState state = panel_match({0, 0, 1});
    state.data.teams.teams[1].eliminated = 1;
    Standings& panel = state.transient.standings;
    panel.teams[0].swap_index = 0;
    panel.alliances.swap_index = 0;
    CHECK(standings_need_drop(state));
    CHECK_FALSE(standings_begin_drop(state));
    CHECK(panel.teams[0].drop_state == DropState::NONE);
    CHECK(panel.alliances.drop_state == DropState::NONE);
    CHECK(state.transient.queued_team_reaction == 0);
}

TEST_CASE("a team's bar eases toward its health over the fullest team's, 0x28F a frame", "[panel]") {
    MatchState state = panel_match({0, 1});
    state.data.frame.most_team_health = 200;
    tick_standings(state);
    const RandomBlock& random = state.data.random;
    // 100 of 200: half the panel's width.
    CHECK(random.health_bar_target[0] == 0x8000);
    CHECK(random.health_bar_shown[0] == 0x10000 - 0x28F);
    CHECK(random.health_bar_shown[1] == 0x10000 - 0x28F);
    // A bar on the move keeps the physics running.
    CHECK(state.data.frame.physics_countdown == 12);
    CHECK(state.transient.lose_control_timer == 12);
}

TEST_CASE("a bar a step from its target snaps to it, rises a step at a time, and at rest holds nothing", "[panel]") {
    MatchState state = panel_match({0});
    state.data.frame.most_team_health = 100;
    RandomBlock& random = state.data.random;
    random.health_bar_shown[0] = 0x10000 - 0x28F;
    tick_standings(state);
    CHECK(random.health_bar_shown[0] == 0x10000);
    CHECK(state.data.frame.physics_countdown == 12);
    state.data.frame.physics_countdown = 0;
    state.transient.lose_control_timer = 0;
    tick_standings(state);
    CHECK(random.health_bar_shown[0] == 0x10000);
    CHECK(state.data.frame.physics_countdown == 0);
    CHECK(state.transient.lose_control_timer == 0);
    random.health_bar_shown[0] = 0;
    tick_standings(state);
    CHECK(random.health_bar_shown[0] == 0x28F);
}

TEST_CASE("the turn's damage still to show counts in the bar, unless the team is out", "[panel]") {
    MatchState state = panel_match({0});
    state.data.frame.most_team_health = 100;
    give_worms(state, 1, {90});
    state.data.teams.teams[0].worms[0].pending_damage = 10;
    tick_standings(state);
    CHECK(state.data.random.health_bar_target[0] == 0x10000);
    state.data.teams.teams[0].eliminated = 1;
    tick_standings(state);
    // 90 << 16 over 100.
    CHECK(state.data.random.health_bar_target[0] == 58982);
}

TEST_CASE("with no fullest team a bar's target is its team's whole total; before 0x36 it is noted", "[panel]") {
    MatchState state = panel_match({0});
    state.settings.logic_version = 0x36;
    tick_standings(state);
    CHECK(state.data.random.health_bar_target[0] == 100 << 16);

    MatchState old = panel_match({0});
    old.settings.logic_version = 0x35;
    tick_standings(old);
    CHECK(noted(old, "standings with no health end the match"));
    CHECK(old.data.random.health_bar_target[0] == 0x10000);
    CHECK(old.data.random.health_bar_shown[0] == 0x10000);
}
