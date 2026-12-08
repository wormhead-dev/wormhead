// SPDX-License-Identifier: GPL-3.0-or-later
// Who plays next and a turn's start (turn_start.cc): the physics hold, the
// questions the turn asks of the worm records, the round-robin scheduler and
// the turn's start with the turn's new wind.
#include <manager/turn.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <type_traits>
#include <utility>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// The match generator's state after `count` draws on `frame`.
std::uint32_t after_draws(std::uint32_t state, std::uint32_t frame, int count) {
    wh::math::MatchRandom random(state);

    for (int draw = 0; draw < count; ++draw) {
        random.next(frame);
    }

    return random.state();
}

// The turn's start for `team`, run by the manager.
void start(TestMatch& match, std::int32_t team) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            start_turn(object, delivery, team);
        }
    });
}

// Three teams of one worm, each its own alliance, with the scheduler's
// cursors on each alliance's first team and alliance 0 to play next.
TestMatch scheduled_match() {
    TestMatch match({1, 1, 1});
    ManagerTurnBlock& turn = match.manager().turn;
    turn.scheduler_team_count = 3;
    turn.cursors.teams = {1, 2, 3, 0, 0, 0};
    return match;
}

// Team 1 (two worms) and team 2 (one) before team 1's turn starts. A fixed
// wind of strength 0 keeps the wind from drawing, so the only draw is the
// greeting of the worm whose turn it is.
TestMatch starting_match() {
    TestMatch match({2, 1});
    Settings& settings = match.state.settings;
    settings.fixed_wind = true;
    settings.turn_seconds = 45;
    settings.retreat_seconds = 3;
    return match;
}

// One team whose worm stands 130 px from the map's left edge, before its
// turn, under a wind of up to 50 that leans as far as the scheme allows.
TestMatch windy_match(std::int32_t map_width) {
    TestMatch match({1});
    match.state.settings.max_wind = 50;
    match.state.settings.wind_bias = 255;
    match.state.setup.map_width = map_width;
    return match;
}

Fixed landscape_target_wind(TestMatch& match) {
    return match.state.objects.get<LandscapeEntity>(match.landscape).block.target_wind;
}

}  // namespace

TEST_CASE("holding the physics sets both countdowns unless they are held below minus its frames", "[turn start]") {
    TestMatch match({1});
    FrameBlock& frame = match.state.data.frame;
    MatchTransient& transient = match.state.transient;
    frame.physics_countdown = 3;
    transient.lose_control_timer = 40;
    hold_physics(match.state, 12);
    CHECK(frame.physics_countdown == 12);
    // Running longer than the hold is cut short too.
    CHECK(transient.lose_control_timer == 12);

    // -12 is not below -12; -13 is.
    frame.physics_countdown = -12;
    transient.lose_control_timer = -13;
    hold_physics(match.state, 12);
    CHECK(frame.physics_countdown == 12);
    CHECK(transient.lose_control_timer == -13);

    frame.physics_countdown = -100;
    transient.lose_control_timer = 0;
    hold_physics(match.state, 50);
    CHECK(frame.physics_countdown == -100);
    CHECK(transient.lose_control_timer == 50);
}

TEST_CASE("a worm is out of control while it flies, tumbles, lies fallen, is off the side or drowns", "[turn start]") {
    TestMatch match({1});

    for (const WormState state : {WormState::FLYING, WormState::TUMBLING, WormState::FALLEN, WormState::OFF_SIDE,
                                  WormState::DROWNING, WormState::TUMBLING_NEW}) {
        match.record(1, 1).control_state = state;
        CHECK(worm_out_of_control(match.state, 1, 1));
    }

    for (const WormState state :
         {WormState::IDLE, WormState::JET_PACK, WormState::LANDED_DEAD, WormState::SWIMMING, WormState::DEAD}) {
        match.record(1, 1).control_state = state;
        CHECK_FALSE(worm_out_of_control(match.state, 1, 1));
    }
}

TEST_CASE("a worm waits to be placed only in a team still in play", "[turn start]") {
    TestMatch match({2, 1});
    TeamRegion& teams = match.state.data.teams;
    CHECK_FALSE(worm_awaits_placement(match.state));
    match.record(2, 1).control_state = WormState::AWAITING_SPAWN;
    CHECK(worm_awaits_placement(match.state));
    teams.teams[1].eliminated = 1;
    CHECK_FALSE(worm_awaits_placement(match.state));
    teams.teams[1].eliminated = 0;
    // The match's team count bounds the search...
    teams.team_count = 1;
    CHECK_FALSE(worm_awaits_placement(match.state));
    // ...as do the six team records, whatever the count says.
    teams.team_count = 7;
    CHECK(worm_awaits_placement(match.state));
    match.record(2, 1).control_state = WormState::IDLE;
    CHECK_FALSE(worm_awaits_placement(match.state));
    // A record past the team's worms is no worm.
    match.record(1, 3).control_state = WormState::AWAITING_SPAWN;
    CHECK_FALSE(worm_awaits_placement(match.state));
}

TEST_CASE("a worm out of health stands until it is dead, among the manager's teams", "[turn start]") {
    TestMatch match({2, 1});
    Manager& manager = match.manager();
    manager.frame.team_count = 2;
    // The records past each team's worms have no health either; they are no
    // worms.
    CHECK_FALSE(dead_worm_standing(manager, match.state));
    match.record(2, 1).health = 0;
    CHECK(dead_worm_standing(manager, match.state));
    match.record(2, 1).control_state = WormState::DEAD;
    CHECK_FALSE(dead_worm_standing(manager, match.state));
    match.record(2, 1).control_state = WormState::IDLE;
    // The manager's own team count bounds the search, six teams at most.
    manager.frame.team_count = 1;
    CHECK_FALSE(dead_worm_standing(manager, match.state));
    manager.frame.team_count = 7;
    CHECK(dead_worm_standing(manager, match.state));
    match.record(2, 1).health = 100;
    CHECK_FALSE(dead_worm_standing(manager, match.state));
}

TEST_CASE("damage is still to show while a worm of the manager's teams has some pending", "[turn start]") {
    TestMatch match({1, 2});
    Manager& manager = match.manager();
    manager.frame.team_count = 2;
    CHECK_FALSE(damage_to_show(manager, match.state));
    match.record(2, 2).pending_damage = 5;
    CHECK(damage_to_show(manager, match.state));
    manager.frame.team_count = 1;
    CHECK_FALSE(damage_to_show(manager, match.state));
    manager.frame.team_count = 7;
    CHECK(damage_to_show(manager, match.state));
    match.record(2, 2).pending_damage = 0;
    match.record(2, 3).pending_damage = 5;
    CHECK_FALSE(damage_to_show(manager, match.state));
}

TEST_CASE("before logic version 22 each alliance opens with the team its opening number names", "[turn start]") {
    TestMatch match({1, 1});
    Settings& settings = match.state.settings;
    settings.logic_version = 21;
    settings.first_alliance = -1;
    settings.alliance_opening_team = {2, 0, 5, 0, 0, 0};
    TurnCursors& cursors = match.manager().turn.cursors;
    seed_turn_cursors(match.manager(), match.state);
    // The alliance before the first turn's, sign-extended.
    CHECK(cursors.alliance == 0xFFFFFFFFu);
    // Opening team n is team n + 1; the third alliance does not exist.
    CHECK(cursors.teams[0] == 3u);
    CHECK(cursors.teams[1] == 1u);
    CHECK(cursors.teams[2] == 0u);
}

TEST_CASE("an alliance opens with the team its number counts among its own teams in roster order", "[turn start]") {
    TestMatch match({1, 1, 1, 1});
    match.set_alliance(3, 0);
    match.set_alliance(4, 1);
    Settings& settings = match.state.settings;
    settings.alliance_count = 2;
    settings.first_alliance = 1;
    settings.alliance_opening_team = {1, 0, 0, 0, 0, 0};
    TurnCursors& cursors = match.manager().turn.cursors;
    seed_turn_cursors(match.manager(), match.state);
    CHECK(cursors.alliance == 1u);
    // Alliance 0's second team is team 3; alliance 1's first is team 2.
    CHECK(cursors.teams[0] == 3u);
    CHECK(cursors.teams[1] == 2u);
}

TEST_CASE("an opening number past the alliance's teams runs off the end of the roster", "[turn start]") {
    TestMatch match({1, 1});
    Settings& settings = match.state.settings;
    settings.alliance_opening_team = {10, 0, 0, 0, 0, 0};
    TurnCursors& cursors = match.manager().turn.cursors;
    seed_turn_cursors(match.manager(), match.state);
    // The count ran out at the scheme's two teams.
    CHECK(cursors.teams[0] == 3u);
    CHECK(cursors.teams[1] == 2u);
    // A team count past the six roster entries stops at the sixth.
    settings.team_count = 7;
    seed_turn_cursors(match.manager(), match.state);
    CHECK(cursors.teams[0] == 7u);
}

TEST_CASE("the scheduler gives each alliance its turn in order and each alliance's teams theirs", "[turn start]") {
    TestMatch match = scheduled_match();
    // Teams 1 and 3 are alliance 0, team 2 alliance 1.
    match.set_alliance(3, 0);
    match.state.settings.alliance_count = 2;
    Manager& manager = match.manager();
    CHECK(next_turn_team(manager, match.state) == 1);
    CHECK(next_turn_team(manager, match.state) == 2);
    CHECK(next_turn_team(manager, match.state) == 3);
    CHECK(next_turn_team(manager, match.state) == 2);
    CHECK(next_turn_team(manager, match.state) == 1);
    CHECK(manager.turn.cursors.alliance == 1u);
    CHECK(manager.turn.cursors.teams[0] == 2u);
    CHECK(manager.turn.cursors.teams[1] == 3u);
}

TEST_CASE("a peek moves no cursor; the host's peek keeps its copy apart and the spawn flag", "[turn start]") {
    TestMatch match = scheduled_match();
    match.set_alliance(3, 0);
    match.state.settings.alliance_count = 2;
    Manager& manager = match.manager();
    const TurnCursors before = manager.turn.cursors;
    const auto same = [](const TurnCursors& left, const TurnCursors& right) {
        return left.alliance == right.alliance && left.teams == right.teams &&
               left.placing_worms == right.placing_worms;
    };
    // It keeps the cursors in saved_cursors while it picks.
    CHECK(peek_next_turn_team(manager, match.state) == 1);
    CHECK(same(manager.turn.cursors, before));
    CHECK(same(manager.turn.saved_cursors, before));
    // It keeps its own copy: saved_cursors stays as it was.
    manager.turn.saved_cursors = {};
    match.state.data.teams.worm_awaiting_spawn = 1;
    CHECK(peek_next_turn_team_keeping_spawn(manager, match.state) == 1);
    CHECK(same(manager.turn.cursors, before));
    CHECK(same(manager.turn.saved_cursors, TurnCursors{}));
    CHECK(match.state.data.teams.worm_awaiting_spawn == 1u);
}

TEST_CASE("the scheduler passes over teams that are out, without worms or health, and passive teams", "[turn start]") {
    TestMatch match({1, 1, 1, 1, 1});

    for (std::uint32_t team = 2; team <= 5; ++team) {
        match.set_alliance(team, 0);
    }

    match.state.settings.alliance_count = 1;
    Manager& manager = match.manager();
    manager.turn.scheduler_team_count = 5;
    manager.turn.cursors.teams[0] = 1;
    match.state.data.teams.teams[0].eliminated = 1;
    match.state.data.teams.teams[1].worm_count = 0;
    match.record(3, 1).health = 0;
    match.state.settings.roster[3].passive = 1;
    CHECK(next_turn_team(manager, match.state) == 5);
    CHECK(manager.turn.cursors.teams[0] == 1u);
}

TEST_CASE("while worms wait to be placed the scheduler picks only a team with one waiting", "[turn start]") {
    TestMatch match = scheduled_match();
    match.record(2, 1).control_state = WormState::AWAITING_SPAWN;
    Manager& manager = match.manager();
    manager.turn.cursors.placing_worms = 1;
    // Alliance 0's team 1 has none: six tries pass over it, and alliance 1's
    // team 2 is picked.
    CHECK(next_turn_team(manager, match.state) == 2);
    CHECK(manager.turn.cursors.placing_worms == 1u);
    CHECK(manager.turn.cursors.alliance == 2u);
}

TEST_CASE("once every worm is placed the scheduler seeds its cursors again", "[turn start]") {
    TestMatch match = scheduled_match();
    MatchState& state = match.state;
    state.settings.first_alliance = 1;
    state.data.teams.worm_awaiting_spawn = 1;
    Manager& manager = match.manager();
    manager.turn.cursors.placing_worms = 1;
    manager.turn.cursors.teams = {0, 0, 0, 0, 0, 0};
    // The seeded cursors start at alliance 1, whose first team is team 2.
    CHECK(next_turn_team(manager, state) == 2);
    CHECK(manager.turn.cursors.placing_worms == 0u);
    CHECK(state.data.teams.worm_awaiting_spawn == 0u);
    CHECK(manager.turn.cursors.alliance == 2u);
    CHECK(manager.turn.cursors.teams[0] == 1u);
    CHECK(manager.turn.cursors.teams[2] == 3u);
}

TEST_CASE("a turn order without alliances or teams is noted and gives no team", "[turn start]") {
    TestMatch no_teams = scheduled_match();
    no_teams.manager().turn.scheduler_team_count = 0;
    CHECK(next_turn_team(no_teams.manager(), no_teams.state) == 0);
    CHECK(noted(no_teams.state, "a division WA.exe faults on (a turn order without alliances or teams)"));

    TestMatch no_alliances = scheduled_match();
    no_alliances.state.settings.alliance_count = 0;
    CHECK(next_turn_team(no_alliances.manager(), no_alliances.state) == 0);
    CHECK(noted(no_alliances.state, "a division WA.exe faults on (a turn order without alliances or teams)"));
}

TEST_CASE("an alliance cursor outside the six alliances is noted and gives no team", "[turn start]") {
    for (const std::uint32_t cursor : {6u, 0xFFFFFFFFu}) {
        TestMatch match = scheduled_match();
        Manager& manager = match.manager();
        manager.turn.cursors.alliance = cursor;
        CHECK(next_turn_team(manager, match.state) == 0);
        CHECK(noted(match.state, "an alliance cursor past the six alliances"));
    }
}

TEST_CASE("a team cursor outside the six teams is noted and passed over", "[turn start]") {
    for (const std::uint32_t cursor : {0u, 7u}) {
        TestMatch match = scheduled_match();
        Manager& manager = match.manager();
        manager.turn.cursors.teams[0] = cursor;
        CHECK(next_turn_team(manager, match.state) == 1);
        CHECK(noted(match.state, "a team cursor past the six teams"));
    }
}

TEST_CASE("with no team left to play the scheduler gives none", "[turn start]") {
    TestMatch match = scheduled_match();
    for (TeamRecord& record : match.state.data.teams.teams) {
        record.eliminated = 1;
    }

    Manager& manager = match.manager();
    CHECK(next_turn_team(manager, match.state) == 0);
    // Six tries over the three alliances, six over each one's teams: every
    // cursor is back where it was.
    CHECK(manager.turn.cursors.alliance == 0u);
    CHECK(manager.turn.cursors.teams[0] == 1u);
    CHECK(manager.turn.cursors.teams[1] == 2u);
}

TEST_CASE("peeking at the next team leaves the scheduler where it was", "[turn start]") {
    TestMatch match = scheduled_match();
    Manager& manager = match.manager();
    manager.turn.cursors.alliance = 1;
    CHECK(peek_next_turn_team(manager, match.state) == 2);
    CHECK(peek_next_turn_team(manager, match.state) == 2);
    CHECK(manager.turn.cursors.alliance == 1u);
    CHECK(manager.turn.cursors.teams[1] == 2u);
    // The scheduler's state while it peeked is kept.
    CHECK(manager.turn.saved_cursors.alliance == 1u);
    CHECK(next_turn_team(manager, match.state) == 2);
    CHECK(peek_next_turn_team(manager, match.state) == 3);
}

TEST_CASE("a turn's start gives the team its turn, its worm and the turn's time", "[turn start]") {
    TestMatch match = starting_match();
    MatchState& state = match.state;
    ManagerTurnBlock& turn = match.manager().turn;
    TeamRecord& record = state.data.teams.teams[0];
    state.data.random.event_this_turn = 1;
    state.data.teams.turn_kills = 2;
    state.data.teams.teams[0].previous_alliance_group = 40;  // the last turn's damage
    record.flags = 0xFF;
    record.hud_figure = 30;
    turn.turn_time_doublings = 2;
    turn.crate_shower_started = 1;
    turn.setup_queue_call_pending = 1;
    turn.round_time_left_ms = 200001;
    state.world.water.wind = 5;
    start(match, 1);
    CHECK(turn.team == 1u);
    // Message NEXT_WORM moved the team on to its next worm, whose turn it is
    // (message TURN_STARTS).
    CHECK(match.team(1).block.worm == 2);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.worm(1, 2).block.has_turn == 1u);
    CHECK(record.active_worm == 2u);
    CHECK(turn.worm == 2u);
    CHECK(turn.active_worm_x == Fixed::from_int(160));
    CHECK(turn.active_worm_y == Fixed::from_int(500));
    CHECK(turn.turn_time_left_ms == 45000);
    CHECK(turn.smoothed_turn_time_ms == 45000u);
    CHECK(turn.retreat_time_total_ms == 3000u);
    // The round's time is rounded up to the second.
    CHECK(turn.round_time_left_ms == 201000u);
    CHECK(turn.last_team == 1u);
    CHECK(turn.last_worm == 2u);
    CHECK(turn.speech_team == 1u);
    CHECK(match.manager().frame.panel_target == 0x10000);
    CHECK(turn.timer_target == 0x10000u);
    CHECK(state.data.random.event_this_turn == 0u);
    CHECK(state.data.teams.turn_kills == 0u);
    CHECK(state.data.teams.teams[0].previous_alliance_group == 0);
    // Bits 0, 1, 2 and 4 of the team's flags were the last turn's utilities.
    CHECK(record.flags == 0xE8u);
    CHECK(turn.turn_time_doublings == 0u);
    CHECK(turn.crate_shower_started == 0u);
    CHECK(turn.animated_value == 30);
    CHECK(turn.animated_value_target == 30);
    CHECK(turn.turn_number == 1);
    CHECK(state.data.frame.turn_team == 1u);
    CHECK(turn.setup_queue_call_pending == 0u);
    CHECK(state.transient.sync.computer_turn == 0u);
    // The fixed wind of strength 0 blows (message SET_WIND_TARGET).
    CHECK(state.world.water.wind == 0);
    // Only the worm's greeting was said.
    CHECK(state.transient.lines.head == 1u);
    CHECK(state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("an exact round time is kept to the millisecond", "[turn start]") {
    TestMatch match = starting_match();
    match.state.settings.round_time_exact = true;
    match.manager().turn.round_time_left_ms = 200001;
    start(match, 1);
    CHECK(match.manager().turn.round_time_left_ms == 200001u);
}

TEST_CASE("each turn's start in the round's last three minutes says a line", "[turn start]") {
    // The worm's greeting is the board's first line; the round's warning a
    // second. Each is picked with a draw.
    for (const auto& [round_ms, lines] : {std::pair{180000u, 1u}, std::pair{179999u, 2u}, std::pair{0u, 1u}}) {
        TestMatch match = starting_match();
        match.state.settings.round_time_exact = true;
        match.manager().turn.round_time_left_ms = round_ms;
        start(match, 1);
        CHECK(match.state.transient.lines.head == lines);
        CHECK(match.state.data.random.match_random == after_draws(0, 0, static_cast<int>(lines)));
    }
}

TEST_CASE("the turn's worm may be chosen when the scheme allows it and two of the team's worms stand", "[turn start]") {
    TestMatch match = starting_match();
    match.state.settings.worm_select = WormSelect::CHOSEN;
    start(match, 1);
    CHECK(match.state.data.frame.worm_select == 1u);

    TestMatch alone = starting_match();
    alone.state.settings.worm_select = WormSelect::CHOSEN;
    alone.record(1, 2).health = 0;
    start(alone, 1);
    CHECK(alone.state.data.frame.worm_select == 0u);

    // The roster's worm count decides which worms are counted.
    TestMatch empty = starting_match();
    empty.state.settings.worm_select = WormSelect::CHOSEN;
    empty.state.settings.roster[0].worm_count = 0;
    start(empty, 1);
    CHECK(empty.state.data.frame.worm_select == 0u);
}

TEST_CASE("once sudden death has begun the scheme may take the worm's choice away", "[turn start]") {
    for (const auto& [until_sudden_death, chosen] : {std::pair{true, 0u}, std::pair{false, 1u}}) {
        TestMatch match = starting_match();
        match.state.settings.worm_select = WormSelect::CHOSEN;
        match.state.settings.worm_select_until_sudden_death = until_sudden_death;
        match.state.transient.sudden_death_begun = 1;
        start(match, 1);
        CHECK(match.state.data.frame.worm_select == chosen);
    }
}

TEST_CASE("logic versions -1 to 1 let the worm be chosen in sudden death, from two standing worms", "[turn start]") {
    TestMatch match = starting_match();
    Settings& settings = match.state.settings;
    settings.logic_version = 1;
    settings.worm_select = WormSelect::CHOSEN;
    settings.worm_select_until_sudden_death = true;
    match.state.transient.sudden_death_begun = 1;
    start(match, 1);
    CHECK(match.state.data.frame.worm_select == 1u);

    TestMatch alone = starting_match();
    alone.state.settings.logic_version = 1;
    alone.state.settings.worm_select = WormSelect::CHOSEN;
    alone.record(1, 2).health = 0;
    start(alone, 1);
    CHECK(alone.state.data.frame.worm_select == 0u);

    TestMatch unchosen = starting_match();
    unchosen.state.settings.logic_version = -1;
    start(unchosen, 1);
    CHECK(unchosen.state.data.frame.worm_select == 0u);
}

TEST_CASE("before logic version -1 the worm may be chosen even from a team with one worm standing", "[turn start]") {
    TestMatch match = starting_match();
    match.state.settings.logic_version = -2;
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.record(1, 2).health = 0;
    start(match, 1);
    CHECK(match.state.data.frame.worm_select == 1u);
}

TEST_CASE("a roster worm count past the eight worms is noted", "[turn start]") {
    TestMatch match = starting_match();
    match.state.settings.worm_select = WormSelect::CHOSEN;
    match.state.settings.roster[0].worm_count = 9;
    start(match, 1);
    CHECK(noted(match.state, "a roster worm count past the eight worms"));
    // The two worms standing among the first eight still count.
    CHECK(match.state.data.frame.worm_select == 1u);
}

TEST_CASE("a team whose turn's worm has gone from the tree ends the match before its turn starts", "[turn start]") {
    TestMatch match = starting_match();
    // Message NEXT_WORM moves the team on to worm 2, whose object is gone.
    match.state.objects.remove(match.worm_id(1, 2));
    start(match, 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    // The start stopped after message TURN_STARTS.
    const ManagerTurnBlock& turn = match.manager().turn;
    CHECK(turn.team == 1u);
    CHECK(turn.turn_time_left_ms == 45000);
    CHECK(turn.last_team == 0u);
    CHECK(turn.timer_target == 0u);
    CHECK(turn.turn_number == 0);
    CHECK(match.state.data.frame.turn_team == 0u);
}

TEST_CASE("a worm waiting to be placed gets ten seconds and no wind", "[turn start]") {
    TestMatch match = windy_match(1000);
    match.state.settings.turn_seconds = 45;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    match.state.world.water.wind = 777;
    ManagerTurnBlock& turn = match.manager().turn;
    turn.setup_queue_call_pending = 1;
    start(match, 1);
    CHECK(turn.turn_time_left_ms == 10000);
    CHECK(turn.worm == 1u);
    // A worm not yet placed has no position to take.
    CHECK(turn.active_worm_x == Fixed());
    CHECK(match.state.world.water.wind == 777);
    // Only the worm's greeting drew.
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
    // The setup queue's call waits for the worms to be placed.
    CHECK(turn.setup_queue_call_pending == 1u);
}

TEST_CASE("the turn of a team without a player is a computer's", "[turn start]") {
    TestMatch match = starting_match();
    match.state.settings.roster[0].player = -1;
    start(match, 1);
    CHECK(match.state.transient.sync.computer_turn == 1u);
}

TEST_CASE("the turn count stands still while the worms are being placed", "[turn start]") {
    TestMatch match = starting_match();
    ManagerTurnBlock& turn = match.manager().turn;
    turn.cursors.placing_worms = 1;
    turn.turn_number = 4;
    start(match, 1);
    CHECK(turn.turn_number == 4);
}

TEST_CASE("a turn's start clears the last turn's sync flags, speed and gravity", "[turn start]") {
    TestMatch match = starting_match();
    TurnSync& sync = match.state.transient.sync;
    sync = {.computer_turn = 1,
            .snapshot_frame = 9,
            .ready = 1,
            .snapshot_taken = 1,
            .replay_requested = 1,
            .replaying = 1,
            .replay_slowdown_over = 1};
    match.state.transient.replay_wanted = 1;
    match.state.data.frame.movement_speed = 2;
    match.state.data.frame.gravity_percent = 50;
    start(match, 1);
    CHECK(sync == TurnSync{.snapshot_frame = 9});
    CHECK(match.state.transient.replay_wanted == 0u);
    CHECK(match.state.data.frame.movement_speed == 1u);
    CHECK(match.state.data.frame.gravity_percent == 100);
}

TEST_CASE("the turn's wind leans away from the side its worm stands on", "[turn start]") {
    // On the left of a wide map: the strongest wind to the right, 10/35 of
    // the scheme's strength in 16.16, picked with one draw.
    TestMatch left = windy_match(1000);
    start(left, 1);
    CHECK(left.state.world.water.wind == 9362);
    CHECK(landscape_target_wind(left) == Fixed::from_raw(9362));
    CHECK(left.state.data.random.match_random == after_draws(0, 0, 2));

    // Right of the middle of a narrow map: to the left.
    TestMatch right = windy_match(100);
    start(right, 1);
    CHECK(right.state.world.water.wind == -9362);
    CHECK(right.state.data.random.match_random == after_draws(0, 0, 2));
}

TEST_CASE("the wind draws ten times at most for one that differs from the last", "[turn start]") {
    TestMatch match = windy_match(1000);
    // The strongest wind to the right already blows; every draw gives it again.
    match.state.world.water.wind = 18724;
    start(match, 1);
    CHECK(match.state.world.water.wind == 9362);
    // The greeting's draw and ten for the wind.
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 11));
}

TEST_CASE("a fixed wind blows at the scheme's strength without a draw", "[turn start]") {
    TestMatch match = windy_match(1000);
    match.state.settings.fixed_wind = true;
    match.state.settings.max_wind = 70;
    start(match, 1);
    // 70 << 16 over 350.
    CHECK(match.state.world.water.wind == 13107);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("a map without width is noted and changes no wind", "[turn start]") {
    TestMatch match = windy_match(0);
    match.state.world.water.wind = 5;
    start(match, 1);
    CHECK(noted(match.state, "a division WA.exe faults on (the wind on a map without width)"));
    CHECK(match.state.world.water.wind == 5);
}

TEST_CASE("a turn whose worm is no worm object takes no position and changes no wind", "[turn start]") {
    // A gravestone holds worm 1's keys, so it hears the turn's start in the
    // worm's place and the team record keeps the active worm it had.
    for (const std::uint32_t active : {1u, 2u}) {
        TestMatch match = windy_match(1000);
        Gravestone stone{};
        stone.keys = {.first = 17, .second = static_cast<std::uint8_t>(RegistryKind::WORM)};
        match.state.objects.add(match.teams[0], stone);
        match.state.data.teams.teams[0].active_worm = active;
        match.record(1, 2).control_state = WormState::IDLE;
        match.state.world.water.wind = 5;
        start(match, 1);
        // Worm 1's keys find the gravestone; worm 2 has no object at all.
        CHECK(match.manager().turn.worm == active);
        CHECK(match.manager().turn.active_worm_x == Fixed());
        CHECK(match.state.world.water.wind == 5);
        CHECK(match.state.data.random.match_random == 0u);
        CHECK(match.worm(1, 1).block.has_turn == 0u);
    }
}
