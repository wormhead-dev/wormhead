// SPDX-License-Identifier: GPL-3.0-or-later
// The game manager's handler (falling through to its base): what each
// message does to the turn, the frame's events and the match's statistics,
// and what it passes on to the objects below.
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/old_rule_on.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// The manager hears message `id` with these payload words.
void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// The match generator's state after `draws` draws on `frame`.
std::uint32_t after_match_draws(std::uint32_t start, std::uint32_t frame, int draws) {
    wh::math::MatchRandom random(start);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(frame);
    }

    return random.state();
}

LandscapeBlock& landscape_block(TestMatch& match) {
    return match.state.objects.get<LandscapeEntity>(match.landscape).block;
}

// Two teams in two alliances between turns, once everything has settled: no
// event of the manager's runs (their progress is -1) and the round goes on,
// so the turn's update has nothing to do.
TestMatch settled_match() {
    TestMatch match({1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_progress = -1;
    frame.quake_progress = -1;
    frame.flash_progress = -1;
    return match;
}

// Message WEAPON_USED, a weapon used by team 1. The manager reads words 2 and 3 (the
// worm's end of turn is announced only when they differ), word 4 (1 lets the
// shot ready the turn's snapshot), word 6 (0 sets the retreat at once) and
// the weapon in word 7.
struct Shot {
    std::int32_t weapon = 1;
    std::int32_t word_2 = 0;
    std::int32_t word_3 = 1;
    std::int32_t word_4 = 0;
    std::int32_t word_6 = 1;
};

void fire(TestMatch& match, const Shot& shot) {
    tell(match, MessageId::WEAPON_USED, {1, 1, shot.word_2, shot.word_3, shot.word_4, 0, shot.word_6, shot.weapon});
}

// Message WEAPON_PUT_AWAY: team 1's worm 1 put `weapon` away.
void put_away(TestMatch& match, std::int32_t weapon) { tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, weapon}); }

// Message UTILITY_EFFECT: `team` used `utility`.
void use_utility(TestMatch& match, std::int32_t team, Weapon utility) {
    tell(match, MessageId::UTILITY_EFFECT, {team, 0, std::to_underlying(utility)});
}

}  // namespace

TEST_CASE("message PRE_PHYSICS marks the step and runs the world's physics after the objects' part", "[manager]") {
    TestMatch match({1});
    match.state.settings.capture_idle_position = true;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.targetable = 1;
    worm.entity.block.speed_x = Fixed::from_int(1);
    const Fixed start = worm.entity.block.x;
    tell(match, MessageId::PRE_PHYSICS);
    CHECK(match.manager().frame.in_step == 1u);
    // The worm kept its idle place before the physics moved it a pixel.
    CHECK(worm.unhashed.idle_x == start.raw());
    CHECK(worm.entity.block.x == start + Fixed::from_int(1));
}

TEST_CASE("message FRAME runs the objects' frames, then the manager's own work and the turn's update", "[manager]") {
    TestMatch match = settled_match();
    landscape_block(match).target_wind = Fixed::from_raw(0x20000);
    ManagerFrameBlock& frame = match.manager().frame;
    frame.in_step = 1;
    frame.panel_hide_delay = 2;
    tell(match, MessageId::FRAME);
    // The landscape eased its wind one step.
    CHECK(landscape_block(match).wind == Fixed::from_raw(327));
    // The manager's own frame counted its panel delay down.
    CHECK(frame.panel_hide_delay == 1);
    CHECK(frame.in_step == 0u);
    // The turn's update moved the match clock on.
    CHECK(match.state.data.frame.match_time_ms == 20u);
}

TEST_CASE("without a display, a played recording recorded online ends the round once its physics settles",
          "[manager]") {
    TestMatch match = settled_match();
    match.state.settings.plays_recording = true;
    match.state.settings.recorded_online = true;
    tell(match, MessageId::FRAME);
    CHECK(match.state.data.random.game_state == GameState::PLAYBACK_SETTLED);
}

TEST_CASE("a played recording's round goes on while anything runs, on a display, or unless recorded online",
          "[manager]") {
    const auto ends_round = [](auto&& change) {
        TestMatch match = settled_match();
        match.state.settings.plays_recording = true;
        match.state.settings.recorded_online = true;
        change(match);
        tell(match, MessageId::FRAME);
        return match.state.data.random.game_state == GameState::PLAYBACK_SETTLED;
    };
    CHECK(ends_round([](TestMatch&) {}));
    CHECK_FALSE(ends_round([](TestMatch& match) { match.state.data.frame.physics_countdown = 5; }));
    CHECK_FALSE(ends_round([](TestMatch& match) { match.state.transient.lose_control_timer = 5; }));
    CHECK_FALSE(ends_round([](TestMatch& match) { match.state.setup.has_display = true; }));
    CHECK_FALSE(ends_round([](TestMatch& match) { match.state.settings.plays_recording = false; }));
    CHECK_FALSE(ends_round([](TestMatch& match) { match.state.settings.recorded_online = false; }));
}

TEST_CASE("in a played recording not recorded online a falling crate takes its announcement back", "[manager]") {
    const auto announcement_kept = [](bool plays_recording, std::uint32_t falling, bool online) {
        TestMatch match = settled_match();
        // Drawn, so that the recording's round goes on.
        match.state.setup.has_display = true;
        match.state.settings.plays_recording = plays_recording;
        match.state.settings.recorded_online = online;
        match.manager().turn.drop_falling = falling;
        match.manager().turn.drop_announced = 1;
        tell(match, MessageId::FRAME);
        return match.manager().turn.drop_announced == 1u;
    };
    CHECK_FALSE(announcement_kept(true, 1, false));
    CHECK(announcement_kept(true, 1, true));
    CHECK(announcement_kept(true, 0, false));
    CHECK(announcement_kept(false, 1, false));
}

TEST_CASE("message WORM_DIED marks the turn while a team is shown", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::WORM_DIED);
    CHECK(match.manager().turn.worm_died == 0u);
    match.manager().turn.last_team = 1;
    tell(match, MessageId::WORM_DIED);
    CHECK(match.manager().turn.worm_died == 1u);
}

TEST_CASE("message HOME_RUN counts on the shown worm's record", "[manager]") {
    TestMatch match({2});
    match.manager().turn.last_team = 1;
    match.manager().turn.last_worm = 2;
    tell(match, MessageId::HOME_RUN);
    tell(match, MessageId::HOME_RUN);
    CHECK(match.record(1, 2).home_runs == 2u);
    CHECK(match.record(1, 1).home_runs == 0u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("message HOME_RUN without a shown worm is noted", "[manager]") {
    for (const auto& [team, worm] : {std::pair{0u, 1u}, std::pair{1u, 0u}}) {
        TestMatch match({1});
        match.manager().turn.last_team = team;
        match.manager().turn.last_worm = worm;
        tell(match, MessageId::HOME_RUN);
        CHECK(noted(match.state, "message HOME_RUN without a shown worm"));
        CHECK(match.record(1, 1).home_runs == 0u);
    }
}

TEST_CASE("an explosion marks the turn's camera point and reaches every object", "[manager]") {
    TestMatch match({1});
    const Fixed x = match.worm(1, 1).entity.block.x;
    const Fixed y = match.worm(1, 1).entity.block.y + Fixed::from_int(10);
    tell(match, MessageId::EXPLOSION, {1, x.raw(), y.raw(), 100, 30, 0, 0});
    CHECK(match.manager().turn.active_worm_x == x);
    CHECK(match.manager().turn.active_worm_y == y);
    // Ten pixels below the worm, strength 30: a hit of 25.
    CHECK(match.record(1, 1).health == 75);
}

TEST_CASE("before logic version 78 a hit report puts the shown team in its band", "[manager]") {
    // The bands start at 100, 80, 65 and 50 percent.
    for (const auto& [percent, band] : {std::pair{100, 0}, std::pair{80, 1}, std::pair{65, 2}, std::pair{50, 3}}) {
        TestMatch match({1, 1});
        match.state.settings.logic_version = 77;
        match.manager().turn.last_team = 2;
        tell(match, MessageId::EXPLOSION_HIT, {percent});
        const auto& teams = match.manager().turn.status_teams;
        CHECK(teams[static_cast<std::size_t>(band)] == 2u);
        CHECK(std::ranges::count(teams, 0u) == 3);
    }
}

TEST_CASE("a hit report below half, from logic version 78 or with no team shown sets no band", "[manager]") {
    const auto any_band = [](std::int32_t version, std::uint32_t team, std::int32_t percent) {
        TestMatch match({1, 1});
        match.state.settings.logic_version = version;
        match.manager().turn.last_team = team;
        tell(match, MessageId::EXPLOSION_HIT, {percent});
        return std::ranges::count(match.manager().turn.status_teams, 0u) != 4;
    };
    CHECK(any_band(77, 2, 50));
    CHECK_FALSE(any_band(77, 2, 49));
    CHECK_FALSE(any_band(78, 2, 100));
    CHECK_FALSE(any_band(77, 0, 100));
}

TEST_CASE("message END_TURN ends the turn, the manager holding the physics before the team's end", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.team(1).block.has_turn = 1;
    tell(match, MessageId::END_TURN);
    CHECK(manager.turn.team == 0u);
    CHECK(manager.turn.worm == 0u);
    CHECK(manager.turn.turn_end_phase == 1u);
    CHECK(match.team(1).block.has_turn == 0);
    // The team's own end of turn holds the physics for 100 frames after the
    // manager's 12.
    CHECK(match.state.data.frame.physics_countdown == 100);
    CHECK(match.state.transient.lose_control_timer == 100);
}

TEST_CASE("message END_TURN between turns does nothing", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::END_TURN);
    CHECK(match.manager().turn.turn_end_phase == 0u);
    CHECK(match.state.data.frame.physics_countdown == 0);
}

TEST_CASE("a team that gives up on its turn ends it, the manager holding the physics last", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.team(1).block.has_turn = 1;
    tell(match, MessageId::SURRENDER, {1});
    // The team heard it first and is out.
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    CHECK(manager.turn.team == 0u);
    CHECK(manager.turn.turn_end_phase == 1u);
    // 12 frames, after the team's own end of turn held 100.
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
}

TEST_CASE("a team that gives up out of turn leaves the turn alone", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.team = 2;
    manager.turn.worm = 1;
    tell(match, MessageId::SURRENDER, {1});
    CHECK(match.state.data.teams.teams[0].eliminated == 1u);
    CHECK(manager.turn.team == 2u);
    CHECK(manager.turn.turn_end_phase == 0u);
    CHECK(match.state.data.frame.physics_countdown == 0);
}

TEST_CASE("from logic version 487 a weapon choice during the retreat is dropped", "[manager]") {
    // The weapon the team holds once the manager has passed the choice on.
    const auto chosen = [](std::uint32_t retreat, std::int32_t version) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        match.manager().turn.retreat_active = retreat;
        Team& team = match.team(1);
        team.block.has_turn = 1;
        team.block.weapon_choice_open = 1;
        match.state.data.teams.inventories[0].counts[5] = 3;
        tell(match, MessageId::SELECT_WEAPON, {1, 1, 5});
        return match.team(1).block.weapon;
    };
    CHECK(chosen(1, 487) == Weapon::NONE);
    CHECK(chosen(1, 486) == Weapon::SHEEP_LAUNCHER);
    CHECK(chosen(0, 487) == Weapon::SHEEP_LAUNCHER);
}

TEST_CASE("message SUDDEN_DEATH runs the round's time out and, unless the scheme says not, sudden death is a turn away",
          "[manager]") {
    TestMatch match({1});
    match.manager().turn.round_time_left_ms = 5000;
    tell(match, MessageId::SUDDEN_DEATH);
    CHECK(match.manager().turn.round_time_left_ms == 0u);
    CHECK(match.manager().turn.sudden_death_turns == 1u);

    TestMatch kept({1});
    kept.state.settings.no_team_draw_after_delay = true;
    kept.manager().turn.round_time_left_ms = 5000;
    kept.manager().turn.sudden_death_turns = 3;
    tell(kept, MessageId::SUDDEN_DEATH);
    CHECK(kept.manager().turn.round_time_left_ms == 0u);
    CHECK(kept.manager().turn.sudden_death_turns == 3u);
}

TEST_CASE("choosing the next worm moves the turn and the camera to it", "[manager]") {
    TestMatch match({2});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.state.data.frame.worm_select = 1;
    match.team(1).block.has_turn = 1;
    match.state.data.teams.teams[0].active_worm = 1;
    tell(match, MessageId::NEXT_WORM, {1});
    // The team handed its turn to worm 2 first, which made it the team's worm
    // in play.
    CHECK(match.state.data.teams.teams[0].active_worm == 2u);
    CHECK(manager.turn.worm == 2u);
    CHECK(manager.turn.last_team == 1u);
    CHECK(manager.turn.last_worm == 2u);
    CHECK(manager.turn.active_worm_x == match.worm(1, 2).entity.block.x);
    CHECK(manager.turn.active_worm_y == match.worm(1, 2).entity.block.y);
}

TEST_CASE("a worm choice needs the worm select, the turn's team, its worm at rest and no placing", "[manager]") {
    // Whether the team heard the choice: without the turn it only moves on to
    // its next worm.
    const auto passed_on = [](auto&& change) {
        TestMatch match({2, 1});
        Manager& manager = match.manager();
        manager.turn.team = 1;
        manager.turn.worm = 1;
        match.state.data.frame.worm_select = 1;
        match.state.data.teams.teams[0].active_worm = 2;
        change(match);
        tell(match, MessageId::NEXT_WORM, {1});
        return match.team(1).block.worm == 2;
    };
    CHECK(passed_on([](TestMatch&) {}));
    CHECK_FALSE(passed_on([](TestMatch& match) { match.state.data.frame.worm_select = 0; }));
    CHECK_FALSE(passed_on([](TestMatch& match) { match.manager().turn.team = 2; }));
    CHECK_FALSE(passed_on([](TestMatch& match) { match.record(1, 1).turn_running = 1; }));
    CHECK_FALSE(passed_on([](TestMatch& match) {
        match.state.settings.logic_version = 484;
        match.manager().turn.cursors.placing_worms = 1;
    }));
    CHECK(passed_on([](TestMatch& match) { match.state.settings.logic_version = 484; }));
    CHECK(passed_on([](TestMatch& match) {
        match.state.settings.logic_version = 483;
        match.manager().turn.cursors.placing_worms = 1;
    }));
}

TEST_CASE("a worm choice that leaves the team no worm ends the match and the turn stays", "[manager]") {
    TestMatch match({1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.state.data.frame.worm_select = 1;
    match.record(1, 1).health = 0;
    tell(match, MessageId::NEXT_WORM, {1});
    // The team found no worm standing.
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(manager.turn.worm == 1u);
    CHECK(manager.turn.last_team == 0u);
    CHECK(manager.turn.last_worm == 0u);
}

TEST_CASE("the camera stays where it was for a chosen worm still to be placed or gone", "[manager]") {
    const auto choose = [](auto&& change) {
        TestMatch match({2});
        Manager& manager = match.manager();
        manager.turn.team = 1;
        manager.turn.worm = 1;
        manager.turn.active_worm_x = Fixed::from_int(7);
        manager.turn.active_worm_y = Fixed::from_int(8);
        match.state.data.frame.worm_select = 1;
        match.state.data.teams.teams[0].active_worm = 2;
        change(match);
        tell(match, MessageId::NEXT_WORM, {1});
        CHECK(manager.turn.worm == 2u);
        CHECK(manager.turn.last_team == 1u);
        CHECK(manager.turn.last_worm == 2u);
        CHECK(manager.turn.active_worm_x == Fixed::from_int(7));
        CHECK(manager.turn.active_worm_y == Fixed::from_int(8));
    };
    choose([](TestMatch& match) { match.record(1, 2).control_state = WormState::AWAITING_SPAWN; });
    choose([](TestMatch& match) { match.state.objects.remove(match.worm_id(1, 2)); });
}

TEST_CASE("message SHOW_DAMAGE shows the damage and, when the turn's end is reacted to, holds the physics for it",
          "[manager]") {
    TestMatch match({1});
    Manager& manager = match.manager();
    manager.turn.status_teams[0] = 1;
    match.worm(1, 1).block.damage_taken = 7;
    match.record(1, 1).pending_damage = 7;
    tell(match, MessageId::SHOW_DAMAGE);
    // The worm showed its figure first.
    CHECK(match.record(1, 1).pending_damage == 0u);
    CHECK(match.worm(1, 1).block.health_popup_active == 1);
    // A team in a status band is reacted to; the countdowns go to -100, which
    // the shorter holds leave alone.
    CHECK(match.state.data.frame.physics_countdown == -100);
    CHECK(match.state.transient.lose_control_timer == -100);
    CHECK(manager.turn.status_teams[0] == 0u);
    CHECK(manager.turn.reacted == 1u);
}

TEST_CASE("a reaction holds nothing before logic version 168, nor what is held longer already", "[manager]") {
    TestMatch old({1});
    old.state.settings.logic_version = 167;
    old.manager().turn.status_teams[0] = 1;
    tell(old, MessageId::SHOW_DAMAGE);
    CHECK(old.manager().turn.status_teams[0] == 0u);
    CHECK(old.state.data.frame.physics_countdown == 0);
    CHECK(old.state.transient.lose_control_timer == 0);
    CHECK(old.manager().turn.reacted == 1u);

    TestMatch held({1});
    held.manager().turn.status_teams[0] = 1;
    held.state.data.frame.physics_countdown = -150;
    held.state.transient.lose_control_timer = -120;
    tell(held, MessageId::SHOW_DAMAGE);
    CHECK(held.state.data.frame.physics_countdown == -150);
    CHECK(held.state.transient.lose_control_timer == -120);

    // With nothing to react to the countdowns stay too.
    TestMatch quiet({1});
    tell(quiet, MessageId::SHOW_DAMAGE);
    CHECK(quiet.state.data.frame.physics_countdown == 0);
    CHECK(quiet.manager().turn.reacted == 1u);
}

TEST_CASE("a key delays the panel's slide away and takes the worm select away", "[manager]") {
    TestMatch match({1});
    match.state.data.frame.worm_select = 1;
    tell(match, MessageId::KEY_PRESSED, {1, 1});
    CHECK(match.manager().frame.panel_hide_delay == 50);
    CHECK(match.state.data.frame.worm_select == 0u);
    // The worm that pressed it scans for crates again.
    CHECK(match.worm(1, 1).block.pickup_scan_pending == 1u);
    // A delay already running is left as it is.
    match.manager().frame.panel_hide_delay = 20;
    tell(match, MessageId::KEY_PRESSED, {1, 1});
    CHECK(match.manager().frame.panel_hide_delay == 20);
}

TEST_CASE("the scheme may keep the worm select after the worm has moved", "[manager]") {
    TestMatch match({1});
    match.state.settings.worm_select_after_moving = true;
    match.state.data.frame.worm_select = 1;
    tell(match, MessageId::KEY_PRESSED, {1, 1});
    CHECK(match.state.data.frame.worm_select == 1u);
}

TEST_CASE("damage with no shooter shown counts for nobody", "[manager]") {
    for (const auto& [team, worm] : {std::pair{0u, 1u}, std::pair{1u, 0u}}) {
        TestMatch match({1, 1});
        match.manager().turn.last_team = team;
        match.manager().turn.last_worm = worm;
        tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 1});
        CHECK(match.manager().turn.damage_dealt == 0u);
        CHECK(match.record(2, 1).damage_received == 0u);
        CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
    }
}

TEST_CASE("a hit on an enemy counts for the shooter and makes it the victim's killer", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.last_team = 1;
    manager.turn.last_worm = 1;
    match.record(2, 1).health = 80;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 1});
    const WormRecord& victim = match.record(2, 1);
    const WormRecord& shooter = match.record(1, 1);
    // The turn's damage is kept in the first team record's alliance slot.
    CHECK(match.state.data.teams.teams[0].previous_alliance_group == 20);
    CHECK(victim.damage_received == 20u);
    CHECK(victim.killer_team == 1u);
    CHECK(victim.killer_slot == 1u);
    CHECK(shooter.damage_to_enemies == 20u);
    CHECK(shooter.kills == 0u);
    CHECK(shooter.queued_reactions == 0u);
    CHECK(match.state.data.teams.turn_kills == 0u);
    CHECK(manager.turn.damage_dealt == 20u);
    CHECK(manager.turn.kills == 0u);
    CHECK(manager.turn.highest_damage == 20u);
    CHECK(manager.turn.highest_damage_team == 2u);
    CHECK(manager.turn.ally_kill_team == 0u);
    CHECK(manager.turn.self_kill_team == 0u);
    CHECK(manager.turn.killed_by_team == 0u);
}

TEST_CASE("killing an enemy counts the kill and queues the shooter's reaction", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.last_team = 1;
    manager.turn.last_worm = 1;
    match.record(2, 1).health = 0;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 100, 1});
    CHECK(match.state.data.teams.turn_kills == 1u);
    CHECK(match.record(2, 1).damage_received == 100u);
    CHECK(match.record(1, 1).kills == 1u);
    CHECK(match.record(1, 1).queued_reactions == 1u);
    CHECK(manager.turn.kills == 1u);
    CHECK(manager.turn.damage_dealt == 100u);
}

TEST_CASE("damage to an ally counts against the shooter and marks the turn's ally kill", "[manager]") {
    TestMatch match({1, 1});
    match.set_alliance(2, 0);
    Manager& manager = match.manager();
    manager.turn.last_team = 1;
    manager.turn.last_worm = 1;
    match.record(2, 1).health = 50;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 10, 1});
    const WormRecord& shooter = match.record(1, 1);
    CHECK(shooter.damage_to_allies == 10u);
    CHECK(shooter.allies_killed == 0u);
    CHECK(manager.turn.ally_kill_team == 1u);
    CHECK(manager.turn.self_kill_team == 0u);
    match.record(2, 1).health = 0;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 30, 1});
    CHECK(shooter.damage_to_allies == 40u);
    CHECK(shooter.allies_killed == 1u);
    CHECK(shooter.damage_to_enemies == 0u);
    CHECK(shooter.kills == 0u);
    // An ally does not become the victim's killer.
    CHECK(match.record(2, 1).killer_team == 0u);
    CHECK(manager.turn.kills == 1u);
}

TEST_CASE("hurting itself marks the turn's self kill, hurting a teammate its ally kill", "[manager]") {
    TestMatch itself({2});
    itself.manager().turn.last_team = 1;
    itself.manager().turn.last_worm = 1;
    tell(itself, MessageId::HEALTH_LOST, {1, 1, 10, 1});
    CHECK(itself.manager().turn.self_kill_team == 1u);
    CHECK(itself.manager().turn.ally_kill_team == 0u);
    CHECK(itself.record(1, 1).damage_to_allies == 10u);

    TestMatch teammate({2});
    teammate.manager().turn.last_team = 1;
    teammate.manager().turn.last_worm = 1;
    tell(teammate, MessageId::HEALTH_LOST, {1, 2, 10, 1});
    CHECK(teammate.manager().turn.self_kill_team == 0u);
    CHECK(teammate.manager().turn.ally_kill_team == 1u);
}

TEST_CASE("the turn keeps the team that took its hardest hit", "[manager]") {
    TestMatch match({1, 1, 1});
    Manager& manager = match.manager();
    manager.turn.last_team = 1;
    manager.turn.last_worm = 1;
    tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 1});
    tell(match, MessageId::HEALTH_LOST, {3, 1, 10, 1});
    CHECK(manager.turn.highest_damage == 20u);
    CHECK(manager.turn.highest_damage_team == 2u);
    tell(match, MessageId::HEALTH_LOST, {3, 1, 25, 1});
    CHECK(manager.turn.highest_damage == 25u);
    CHECK(manager.turn.highest_damage_team == 3u);
    CHECK(manager.turn.damage_dealt == 55u);
}

TEST_CASE("the turn marks a revenge: the victim's worm was the last to hurt the shooter's", "[manager]") {
    // WA.exe looks for the victim's team and slot as the killer in the
    // shooter's own worm record.
    const auto marked = [](std::uint32_t killer_team, std::uint32_t killer_slot) {
        TestMatch match({2, 2});
        match.manager().turn.last_team = 1;
        match.manager().turn.last_worm = 1;
        match.record(1, 1).killer_team = killer_team;
        match.record(1, 1).killer_slot = killer_slot;
        tell(match, MessageId::HEALTH_LOST, {2, 2, 10, 1});
        return match.manager().turn.killed_by_team;
    };
    CHECK(marked(2, 2) == 1u);
    CHECK(marked(2, 1) == 0u);
    CHECK(marked(1, 2) == 0u);
}

TEST_CASE("a hit whose fourth word is clear, as poison's is, counts nothing", "[manager]") {
    for (const std::int32_t health : {50, 0}) {
        TestMatch match({1, 1});
        Manager& manager = match.manager();
        manager.turn.last_team = 1;
        manager.turn.last_worm = 1;
        match.record(2, 1).health = health;
        tell(match, MessageId::HEALTH_LOST, {2, 1, 20, 0});
        CHECK(match.record(2, 1).damage_received == 0u);
        CHECK(match.record(1, 1).damage_to_enemies == 0u);
        CHECK(match.state.data.teams.teams[0].previous_alliance_group == 0);
        CHECK(match.state.data.teams.turn_kills == 0u);
        CHECK(manager.turn.damage_dealt == 0u);
        CHECK(manager.turn.highest_damage_team == 0u);
    }
}

TEST_CASE("damage to a worm past the roster is noted", "[manager]") {
    for (const auto& [team, worm] : {std::pair{0, 1}, std::pair{7, 1}, std::pair{1, 0}, std::pair{1, 9}}) {
        TestMatch match({1});
        match.manager().turn.last_team = 1;
        match.manager().turn.last_worm = 1;
        tell(match, MessageId::HEALTH_LOST, {team, worm, 10, 1});
        CHECK(noted(match.state, "message HEALTH_LOST for a worm past the roster"));
        CHECK(match.manager().turn.damage_dealt == 0u);
    }
}

TEST_CASE("a weapon past the table is noted and goes no further", "[manager]") {
    for (const std::int32_t weapon : {-1, 71}) {
        TestMatch match({1});
        fire(match, {.weapon = weapon});
        CHECK(noted(match.state, "message WEAPON_USED with a weapon past the table"));
        // The team did not hear it: it owes no ammunition.
        CHECK(match.team(1).block.ammo_owed == 0);
    }
}

TEST_CASE("a shot that ends the turn's shooting tells the team its worm is done", "[manager]") {
    TestMatch match({1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.data.teams.teams[0].flags = 0xF;
    fire(match, {});
    // Message WORM_DONE reached the team and its worm.
    CHECK(match.team(1).block.worm_done == 1);
    CHECK(match.worm(1, 1).block.turn_ending == 1u);
    CHECK(manager.turn.worm_turn_ended == 1u);
    CHECK(manager.turn.shot_ended_turn == 1u);
    CHECK(manager.turn.fired == 1u);
    // The team's flag 8 goes.
    CHECK(match.state.data.teams.teams[0].flags == 0x7u);
    // The team heard the shot as well and owes its ammunition.
    CHECK(match.team(1).block.ammo_owed == 1);
}

TEST_CASE("a shot that ends the turn between turns is left unported", "[manager]") {
    TestMatch match({1});
    match.manager().turn.team = 0;
    match.state.setup.weapons[1].ends_turn = 1;
    match.state.data.teams.teams[0].flags = 0xF;
    fire(match, {});
    CHECK(noted(match.state, "message WEAPON_USED between turns"));
    // The word before the first team record is not the first team's flags.
    CHECK(match.state.data.teams.teams[0].flags == 0xFu);
}

TEST_CASE("a shot that does not end the turn leaves the team's flags and the turn's marks", "[manager]") {
    TestMatch match({1});
    Manager& manager = match.manager();
    manager.turn.team = 1;
    manager.turn.worm = 1;
    match.state.data.teams.teams[0].flags = 0xF;
    fire(match, {});
    CHECK(match.state.data.teams.teams[0].flags == 0xFu);
    CHECK(manager.turn.worm_turn_ended == 0u);
    CHECK(manager.turn.shot_ended_turn == 0u);
    CHECK(manager.turn.fired == 0u);
    CHECK(match.team(1).block.ammo_owed == 1);
}

TEST_CASE("the worm's end of turn is announced once, outside the retreat, unless shots keep the turn", "[manager]") {
    const auto worm_told = [](auto&& change, const Shot& shot) {
        TestMatch match({1});
        match.manager().turn.team = 1;
        match.manager().turn.worm = 1;
        match.state.setup.weapons[1].ends_turn = 1;
        change(match);
        fire(match, shot);
        return match.team(1).block.worm_done == 1;
    };
    const auto unchanged = [](TestMatch&) {};
    CHECK(worm_told(unchanged, {}));
    CHECK_FALSE(worm_told([](TestMatch& match) { match.manager().turn.worm_turn_ended = 1; }, {}));
    CHECK_FALSE(worm_told([](TestMatch& match) { match.manager().turn.retreat_active = 1; }, {}));
    CHECK_FALSE(worm_told(unchanged, {.word_2 = 1, .word_3 = 1}));
    CHECK_FALSE(worm_told([](TestMatch& match) { match.state.settings.shots_keep_turn = true; }, {}));
}

TEST_CASE("a shot sets the retreat at once when its word 6 is clear, or before logic version 371", "[manager]") {
    const auto retreat_after = [](std::int32_t version, std::int32_t word_6) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        match.state.settings.min_retreat_seconds = 1;
        match.state.setup.weapons[1].retreat_time = 3000;
        fire(match, {.word_6 = word_6});
        return match.manager().turn.retreat_time_total_ms;
    };
    CHECK(retreat_after(400, 0) == 3000u);
    CHECK(retreat_after(370, 1) == 3000u);
    CHECK(retreat_after(400, 1) == 0u);
}

TEST_CASE("a shot of a weapon that starts the retreat readies the turn's snapshot", "[manager]") {
    const auto readied = [](auto&& change, const Shot& shot) {
        TestMatch match({1});
        match.state.setup.weapons[1].starts_retreat = 1;
        change(match);
        fire(match, shot);
        return match.state.transient.sync.ready == 1u;
    };
    const auto unchanged = [](TestMatch&) {};
    CHECK(readied(unchanged, {.word_4 = 1}));
    CHECK_FALSE(readied(unchanged, {.word_4 = 2}));
    CHECK_FALSE(readied([](TestMatch& match) { match.state.setup.weapons[1].starts_retreat = 0; }, {.word_4 = 1}));
    // Shots that keep the turn ready it only while worms are being placed.
    CHECK_FALSE(readied([](TestMatch& match) { match.state.settings.shots_keep_turn = true; }, {.word_4 = 1}));
    CHECK(readied(
        [](TestMatch& match) {
            match.state.settings.shots_keep_turn = true;
            match.manager().turn.cursors.placing_worms = 1;
        },
        {.word_4 = 1}));
    // Not once the snapshot is taken, nor during the replay.
    CHECK_FALSE(readied([](TestMatch& match) { match.state.transient.sync.snapshot_taken = 1; }, {.word_4 = 1}));
    CHECK_FALSE(readied([](TestMatch& match) { match.state.transient.sync.replaying = 1; }, {.word_4 = 1}));
}

TEST_CASE("the Select Worm gives the worm select back", "[manager]") {
    const auto select_after = [](AimStyle aim_style, InPlaceType type) {
        TestMatch match({1});
        match.state.setup.weapons[1].aim_style = aim_style;
        match.state.setup.weapons[1].type = std::to_underlying(type);
        fire(match, {});
        return match.state.data.frame.worm_select;
    };
    CHECK(select_after(AimStyle::IN_PLACE, InPlaceType::SELECT_WORM) == 1u);
    CHECK(select_after(AimStyle::IN_PLACE, InPlaceType::SKIP_GO) == 0u);
    CHECK(select_after(AimStyle::TARGETED, InPlaceType::SELECT_WORM) == 0u);
}

TEST_CASE("a weapon's retreat is its own time, the scheme's retreat at the least", "[manager]") {
    const auto retreat = [](std::int32_t time) {
        TestMatch match({1});
        // The least for a worm that keeps control does not apply here.
        match.state.settings.min_retreat_seconds = 4;
        match.state.settings.retreat_seconds = 2;
        match.state.setup.weapons[1].retreat_time = time;
        fire(match, {.word_6 = 0});
        return match.manager().turn.retreat_time_total_ms;
    };
    CHECK(retreat(3000) == 3000u);
    CHECK(retreat(1500) == 2000u);
    // A negative time is no retreat at all.
    CHECK(retreat(-1) == 0u);
    // The time is multiplied by 1000 and divided again in 32 bits: one that
    // overflows comes out negative, and the least applies.
    CHECK(retreat(3000000) == 2000u);
}

TEST_CASE("before logic version 31 the least is the retreat already set", "[manager]") {
    const auto retreat = [](std::int32_t time) {
        TestMatch match({1});
        match.state.settings.logic_version = 30;
        match.state.settings.min_retreat_seconds = 5;
        match.manager().turn.retreat_time_total_ms = 2500;
        match.state.setup.weapons[1].retreat_time = time;
        fire(match, {});
        return match.manager().turn.retreat_time_total_ms;
    };
    CHECK(retreat(1000) == 2500u);
    CHECK(retreat(4000) == 4000u);
}

TEST_CASE("a worm that keeps control gets the least retreat even from a weapon without one", "[manager]") {
    const auto retreat = [](WormState state, std::int32_t time, auto&& change) {
        TestMatch match({1});
        match.manager().turn.team = 1;
        match.manager().turn.worm = 1;
        match.state.settings.min_retreat_seconds = 2;
        match.state.setup.weapons[1].retreat_time = time;
        match.record(1, 1).control_state = state;
        change(match);
        fire(match, {.word_6 = 0});
        return match.manager().turn.retreat_time_total_ms;
    };
    const auto unchanged = [](TestMatch&) {};

    // On the jet pack, the ninja rope, the bungee and the parachute.
    for (const WormState state :
         {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE}) {
        CHECK(retreat(state, -1, unchanged) == 2000u);
    }

    for (const WormState state : {WormState::IDLE, WormState::JUMPING, WormState::LANDING, WormState::FALLING}) {
        CHECK(retreat(state, -1, unchanged) == 0u);
    }

    // A longer retreat stays.
    CHECK(retreat(WormState::JET_PACK, 3000, unchanged) == 3000u);
    // Knocked flying (115), with super weapons from logic version 371.
    const auto super_weapons = [](TestMatch& match) { match.state.settings.super_weapons = SuperWeapons::ON; };
    CHECK(retreat(WormState::KNOCKED, -1, super_weapons) == 2000u);
    CHECK(retreat(WormState::KNOCKED, -1, unchanged) == 0u);
    CHECK(retreat(WormState::KNOCKED, -1, [](TestMatch& match) {
              match.state.settings.super_weapons = SuperWeapons::ON;
              match.state.settings.logic_version = 370;
          }) == 0u);
}

TEST_CASE("putting away a weapon that starts the retreat starts it", "[manager]") {
    TestMatch match({1});
    Manager& manager = match.manager();
    match.state.settings.min_retreat_seconds = 1;
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.starts_retreat = 1;
    weapon.retreat_time = 3000;
    manager.turn.timer_target = 0x10000;
    put_away(match, 1);
    CHECK(manager.turn.retreat_active == 1u);
    CHECK(manager.turn.retreat_time_total_ms == 3000u);
    // The turn's timer box slides away.
    CHECK(manager.turn.timer_target == 0u);
    // The team heard it afterwards.
    CHECK(match.team(1).unhashed.target_handle == 1);
}

TEST_CASE("no retreat starts for a weapon without one, nor when shots keep the turn", "[manager]") {
    const auto starts = [](auto&& change) {
        TestMatch match({1});
        match.state.setup.weapons[1].starts_retreat = 1;
        match.manager().turn.timer_target = 0x10000;
        change(match);
        put_away(match, 1);
        const bool started = match.manager().turn.retreat_active == 1u;
        CHECK((match.manager().turn.timer_target == 0u) == started);
        return started;
    };
    CHECK(starts([](TestMatch&) {}));
    CHECK_FALSE(starts([](TestMatch& match) { match.state.setup.weapons[1].starts_retreat = 0; }));
    CHECK_FALSE(starts([](TestMatch& match) { match.state.settings.shots_keep_turn = true; }));
    // While worms are being placed it starts anyway.
    CHECK(starts([](TestMatch& match) {
        match.state.settings.shots_keep_turn = true;
        match.manager().turn.cursors.placing_worms = 1;
    }));
}

TEST_CASE("from logic version 371 a repeated placed weapon keeps the retreat it had", "[manager]") {
    const auto retreat_after = [](AimStyle aim_style, PlacedType type, std::int32_t version) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        WeaponDef& weapon = match.state.setup.weapons[1];
        weapon.starts_retreat = 1;
        weapon.retreat_time = 3000;
        weapon.aim_style = aim_style;
        weapon.type = std::to_underlying(type);
        match.manager().turn.retreat_time_total_ms = 7000;
        put_away(match, 1);
        CHECK(match.manager().turn.retreat_active == 1u);
        return match.manager().turn.retreat_time_total_ms;
    };
    CHECK(retreat_after(AimStyle::PLACED, PlacedType::REPEATED, 371) == 7000u);
    CHECK(retreat_after(AimStyle::PLACED, PlacedType::SINGLE, 371) == 3000u);
    CHECK(retreat_after(AimStyle::AIMED, PlacedType::REPEATED, 371) == 3000u);
    CHECK(retreat_after(AimStyle::PLACED, PlacedType::REPEATED, 370) == 3000u);
}

TEST_CASE("putting away a weapon past the table is noted and goes no further", "[manager]") {
    for (const std::int32_t weapon : {-1, 71}) {
        TestMatch match({1});
        put_away(match, weapon);
        CHECK(noted(match.state, "message WEAPON_PUT_AWAY with a weapon past the table"));
        CHECK(match.team(1).unhashed.target_handle == 0);
    }
}

TEST_CASE("message CRATE_BONUS adds to the shown team's figure and to the turn's time", "[manager]") {
    TestMatch match({1, 1});
    Manager& manager = match.manager();
    manager.turn.last_team = 2;
    manager.turn.turn_time_left_ms = 3000;
    TeamRecord& record = match.state.data.teams.teams[1];
    record.hud_figure = 10;
    tell(match, MessageId::CRATE_BONUS, {5, 4});
    CHECK(record.hud_figure == 15);
    CHECK(manager.turn.turn_time_left_ms == 7000);
    // Negative words take away.
    tell(match, MessageId::CRATE_BONUS, {-20, -2});
    CHECK(record.hud_figure == -5);
    CHECK(manager.turn.turn_time_left_ms == 5000);
}

TEST_CASE("message CRATE_BONUS with no team shown does nothing", "[manager]") {
    TestMatch match({1});
    match.manager().turn.turn_time_left_ms = 3000;
    tell(match, MessageId::CRATE_BONUS, {5, 4});
    CHECK(match.manager().turn.turn_time_left_ms == 3000);
    CHECK(match.state.data.teams.teams[0].hud_figure == 0);
}

TEST_CASE("messages WAIT and TEAM_READY stop and restart the turn's timer", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::WAIT);
    CHECK(match.manager().turn.timer_frozen == 1u);
    tell(match, MessageId::TEAM_READY);
    CHECK(match.manager().turn.timer_frozen == 0u);
}

TEST_CASE("the Damage x2 utility sets its flag on the team and doubles the frame's multiplier", "[manager]") {
    TestMatch match({1, 1});
    weapon_def(match.state.setup, Weapon::DAMAGEX2).parameter = 4;
    use_utility(match, 2, Weapon::DAMAGEX2);
    CHECK(match.state.data.teams.teams[1].flags == 0x10u);
    CHECK(match.state.data.teams.teams[0].flags == 0u);
    CHECK(match.state.data.frame.movement_speed == 2u);
}

TEST_CASE("the Crate Spy sets its flag, its bit taken modulo 32", "[manager]") {
    TestMatch match({1});
    weapon_def(match.state.setup, Weapon::CRATESPY).parameter = 33;
    use_utility(match, 1, Weapon::CRATESPY);
    CHECK(match.state.data.teams.teams[0].flags == 0x2u);
    CHECK(match.state.data.frame.movement_speed == 1u);
    // The crates' contents show, for a frontend.
    REQUIRE(match.events.told<CratesShown>().size() == 1u);
    CHECK(match.events.told<CratesShown>()[0].team == 1);
}

TEST_CASE("a utility for a team past the roster is noted", "[manager]") {
    for (const std::int32_t team : {0, 7}) {
        TestMatch match({1});
        use_utility(match, team, Weapon::DAMAGEX2);
        CHECK(noted(match.state, "message UTILITY_EFFECT for a team past the roster"));
        // The speed changes before the team is looked at.
        CHECK(match.state.data.frame.movement_speed == 2u);
    }

    TestMatch spy({1});
    use_utility(spy, 7, Weapon::CRATESPY);
    CHECK(noted(spy.state, "message UTILITY_EFFECT for a team past the roster"));
    CHECK(spy.state.data.teams.teams[0].flags == 0u);
}

TEST_CASE("the Double Time counts a doubling, up to the scheme's limit", "[manager]") {
    // From logic version 484 the manager also hears message TURN_TIME_EXTENDED with the
    // count, which changes nothing the simulation keeps.
    TestMatch limited({1});
    limited.state.settings.logic_version = 484;
    limited.state.settings.utility_turn_limit = 2;

    for (int use = 0; use < 3; ++use) {
        use_utility(limited, 1, Weapon::DOUBLE_TIME);
    }

    CHECK(limited.manager().turn.turn_time_doublings == 2u);

    TestMatch unlimited({1});
    unlimited.state.settings.logic_version = 484;

    for (int use = 0; use < 3; ++use) {
        use_utility(unlimited, 1, Weapon::DOUBLE_TIME);
    }

    CHECK(unlimited.manager().turn.turn_time_doublings == 3u);
}

TEST_CASE("before logic version 484 a doubling is counted all the same", "[manager]") {
    TestMatch match({1});
    match.state.settings.logic_version = 483;
    use_utility(match, 1, Weapon::DOUBLE_TIME);
    CHECK(match.manager().turn.turn_time_doublings == 1u);
}

TEST_CASE("any other utility does nothing", "[manager]") {
    TestMatch match({1});
    const StateImage before = write_state(match.state);
    use_utility(match, 1, Weapon::CRATE_SHOWER);
    CHECK(write_state(match.state) == before);
    CHECK(match.state.data.frame.movement_speed == 1u);
}

TEST_CASE("message OLD_RULE_ON turns an old rule on, only before logic version -1", "[manager]") {
    TestMatch current({1});
    const StateImage before = write_state(current.state);
    tell(current, MessageId::OLD_RULE_ON, {std::to_underlying(OldRule::DROP_EXCLUSION_SHIFTED)});
    CHECK(write_state(current.state) == before);

    struct Case {
        OldRule rule;
        std::int32_t drop_shift;
        std::int32_t particle_variant;
        std::int32_t spending_blocked;
    };

    // 2 and 0 are no rule's.
    for (const Case test : {Case{OldRule::DROP_EXCLUSION_SHIFTED, 1, 0, 0}, Case{OldRule::PARTICLE_VARIANT, 0, 1, 0},
                            Case{OldRule::SCORE_SPENDING_BLOCKED, 0, 0, 1}, Case{static_cast<OldRule>(2), 0, 0, 0},
                            Case{static_cast<OldRule>(0), 0, 0, 0}}) {
        CAPTURE(std::to_underlying(test.rule));
        TestMatch old({1});
        old.state.settings.logic_version = -2;
        tell(old, MessageId::OLD_RULE_ON, {std::to_underlying(test.rule)});
        const RandomBlock& random = old.state.data.random;
        CHECK(random.excluded_drop_kind_shift == test.drop_shift);
        CHECK(random.particle_event_variant == test.particle_variant);
        CHECK(random.score_spending_blocked == test.spending_blocked);
        CHECK(old.state.unported.parts.empty());
    }
}

TEST_CASE("message CAMERA, the camera's, holds the camera and changes nothing else", "[manager]") {
    TestMatch match({1});
    const StateImage before = write_state(match.state);
    tell(match, MessageId::CAMERA, {3});
    CHECK(write_state(match.state) == before);
    CHECK(match.state.unported.parts.empty());
    CHECK(match.events.told<CameraHold>() == std::vector{CameraHold{.frames = -3}});
}

TEST_CASE("choosing a weapon, a turn's start and the worm keys let the camera go", "[manager]") {
    for (const MessageId id : {MessageId::SELECT_WEAPON, MessageId::TURN_STARTS, MessageId::SWITCH_WORM}) {
        TestMatch match({1});
        tell(match, id);
        CHECK(match.events.told<CameraHold>() == std::vector{CameraHold{.frames = 0}});
    }
}

TEST_CASE("message ROUND_OVER passes on and marks the manager", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::ROUND_OVER);
    CHECK(match.manager().frame.crowd_called == 1u);
}

TEST_CASE("message SET_WIND_TARGET sets the world's wind and the landscape's target", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::SET_WIND_TARGET, {0x1234});
    CHECK(match.state.world.water.wind == 0x1234);
    CHECK(landscape_block(match).target_wind == Fixed::from_raw(0x1234));
}

TEST_CASE("message STATUS_LINE puts a line on the message board", "[manager]") {
    TestMatch match({1});
    LineQueue& board = match.state.transient.lines;
    // A line of a negative kind is held three times as long.
    tell(match, MessageId::STATUS_LINE, {0, 0, 0, 0, -3});
    CHECK(board.head == 1u);
    CHECK(board.long_hold[0] == 1u);
    // Word 2 clears the board first.
    board.state = LineState::HOLDING;
    tell(match, MessageId::STATUS_LINE, {0, 0, 1, 0, 5});
    CHECK(board.tail == 0u);
    CHECK(board.head == 1u);
    CHECK(board.state == LineState::NONE);
    CHECK(board.long_hold[0] == 0u);
}

TEST_CASE("message WATER_RISE starts the water's rise from its level and holds the physics", "[manager]") {
    TestMatch match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_progress = -1;
    tell(match, MessageId::WATER_RISE, {30, 2});
    CHECK(frame.water_rise_seconds == 2);
    CHECK(frame.water_rise_from == 900 << 16);
    CHECK(frame.water_rise_to == 870 << 16);
    CHECK(frame.water_rise_progress == 0);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
}

TEST_CASE("the water rises no higher than the map's top", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::WATER_RISE, {1000, 2});
    CHECK(match.manager().frame.water_rise_to == 0);
}

TEST_CASE("message FLASH flashes the sky with a line", "[manager]") {
    TestMatch match({1});
    match.state.data.frame.frame = 9;
    match.state.data.random.match_random = 0x77;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.flash_progress = -1;
    tell(match, MessageId::FLASH, {3});
    CHECK(frame.flash_seconds == 3);
    CHECK(frame.flash_progress == 0);
    // One draw picks the line, which joins the board.
    CHECK(match.state.data.random.match_random == after_match_draws(0x77, 9, 1));
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("message RAIN starts a rain of projectiles, announced when the match says so", "[manager]") {
    for (const std::uint32_t announced : {0u, 1u}) {
        TestMatch match({1});
        match.state.setup.announce_events = static_cast<std::uint8_t>(announced);
        match.state.data.random.match_random = 0x77;
        ManagerFrameBlock& frame = match.manager().frame;
        frame.rain_timer_ms = 99;
        tell(match, MessageId::RAIN, {5, 400, 12, 7});
        CHECK(frame.rain_left == 5);
        CHECK(frame.rain_interval_ms == 400);
        CHECK(frame.rain_weapon == Weapon::HANDGUN);
        CHECK(frame.rain_parameter == 7);
        CHECK(frame.rain_timer_ms == 0);
        CHECK(match.state.data.random.event_this_turn == 1u);
        CHECK(match.state.data.random.match_random == after_match_draws(0x77, 0, static_cast<int>(announced)));
        CHECK(match.state.transient.lines.head == announced);
    }
}

TEST_CASE("message EARTHQUAKE starts an earthquake, announced when the match says so", "[manager]") {
    for (const std::uint32_t announced : {0u, 1u}) {
        TestMatch match({1});
        match.state.setup.announce_events = static_cast<std::uint8_t>(announced);
        match.state.data.random.match_random = 0x77;
        ManagerFrameBlock& frame = match.manager().frame;
        frame.quake_progress = -1;
        tell(match, MessageId::EARTHQUAKE, {4, 2});
        CHECK(frame.quake_seconds == 4);
        CHECK(frame.quake_progress == 0);
        // The team whose resting entities the wind is judged against.
        CHECK(match.state.data.random.active_team == 2);
        CHECK(match.state.data.random.event_this_turn == 1u);
        CHECK(match.state.data.random.match_random == after_match_draws(0x77, 0, static_cast<int>(announced)));
        CHECK(match.state.transient.lines.head == announced);
    }
}

TEST_CASE("the scales of justice share the health out, then their message reaches the worms", "[manager]") {
    TestMatch match({1});
    match.record(1, 1).health = 40;
    tell(match, MessageId::SCALES_OF_JUSTICE);
    CHECK(match.state.unported.parts.empty());
    CHECK(match.record(1, 1).health == 40);
    // The worm's shown health heads for its record's.
    CHECK(match.worm(1, 1).block.health_target == 40 << 16);
}

TEST_CASE("the scales of justice queue their sound on the screen at priority 5", "[manager]") {
    TestMatch match({1});
    tell(match, MessageId::SCALES_OF_JUSTICE);
    const std::vector<SoundQueued> queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::SCALES_OF_JUSTICE});
    CHECK(queued[0].priority == 5);
    CHECK(queued[0].volume == Fixed::from_int(1));
    CHECK(queued[0].pitch == Fixed::from_int(1));
    CHECK(queued[0].source.from == Heard::SCREEN);
}

TEST_CASE("any other message passes on to every object below", "[manager]") {
    TestMatch match({1, 1});
    tell(match, MessageId::LOCK_FACING);
    CHECK(match.worm(1, 1).block.facing_locked == 1u);
    CHECK(match.worm(2, 1).block.facing_locked == 1u);
}
