// SPDX-License-Identifier: GPL-3.0-or-later
// Simultaneous team turns and the race's finish.
#include <manager/manager_update.hh>
#include <manager/turn.hh>
#include <match/draws.hh>
#include <match/realtime.hh>
#include <objects/crate.hh>
#include <weapons/weapon_settings.hh>
#include <worms/idle_animations.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_pickup.hh>
#include <worms/worm_weapons.hh>

#include <wh/ids/weapon.hh>
#include <wh/math/random.hh>
#include <wh/sim/checksum/match_checksum.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/match.hh>
#include <wh/sim/reload.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/state_stream.hh>
#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/worm_state.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <set>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

using namespace wh::sim;
using wh::ids::Weapon;
using wh::sim::testing::px;
using wh::sim::testing::TestMatch;
using wh::sim::testing::TestWorld;

namespace {

void as_manager(TestMatch& match, auto&& work) {
    match.call(match.root, [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            work(object, delivery);
        }
    });
}

// Starting a turn for `team`, and the turn's teardown.
void start(TestMatch& match, std::int32_t team) {
    as_manager(match, [&](Manager& manager, MatchDelivery& delivery) { start_turn(manager, delivery, team); });
}

void end(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { end_turn(manager, delivery); });
}

// The manager's update, as the end of its frame runs it.
void update(TestMatch& match) {
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { update_turn(manager, delivery); });
}

// The manager hears message `id` with these payload words.
void tell(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.root, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

// Teams of one worm each, every one its own alliance, with a 45-second turn
// and a fixed wind of strength 0 (the wind draws nothing).
TestMatch teams(std::initializer_list<int> worms) {
    TestMatch match(worms);
    Settings& settings = match.state.settings;
    settings.win_condition = WinCondition::LAST_ALLIANCE;
    settings.fixed_wind = true;
    settings.turn_seconds = 45;
    return match;
}

// Three teams under the race mode.
TestMatch race() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state, RealtimeRule{});
    return match;
}

std::uint8_t playing(const TestMatch& match) { return match.state.realtime.value().playing; }

// A fidget is due: the idle animation is in the last tenth of its frame.
constexpr std::int32_t FRAME_END = 0xF000;

// Team 1's worm fidgets, after team 2's when `other_first`: its cooldown, its
// team's generator and the match's.
std::tuple<std::int32_t, std::uint32_t, std::uint32_t> fidget(bool realtime, bool other_first) {
    TestMatch match = teams({1, 1});
    if (realtime) {
        enable_realtime(match.state, RealtimeRule{});
    }

    wh::sim::testing::time_sprites(match.state);

    for (std::uint32_t team = 1; team <= 2; ++team) {
        Worm& worm = match.worm(team, 1);
        worm.animation = {};
        worm.animation.glyph = 185;
        worm.animation.value = FRAME_END;
    }

    if (other_first) {
        static_cast<void>(pick_idle_animation(match.worm(2, 1), match.state));
    }

    static_cast<void>(pick_idle_animation(match.worm(1, 1), match.state));
    const std::uint32_t own = realtime ? match.state.realtime.value().team_random[0] : 0;
    return {match.worm(1, 1).block.idle_animation_cooldown, own, match.state.data.random.match_random};
}

}  // namespace

TEST_CASE("without the rule only the holder's team plays and the checksum gains nothing", "[realtime]") {
    TestMatch match = teams({1, 1, 1});
    start(match, 1);
    CHECK(match.team(1).block.has_turn == 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(realtime_plays(match.state, 1));
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK_FALSE(realtime_plays(match.state, 0));
    CHECK_FALSE(realtime_active(match.state));
    CHECK_FALSE(realtime_turn(match.state));
    CHECK_FALSE(realtime_keeps_turn(match.state));
    CHECK(realtime_checksum(match.state) == 0);
    CHECK_FALSE(match.state.realtime.has_value());
}

TEST_CASE("the rule moves the match to the WORMHEAD logic version and acts only under it", "[realtime]") {
    TestMatch match = race();
    CHECK(match.state.settings.logic_version == WORMHEAD_LOGIC_VERSION);
    CHECK(realtime_active(match.state));
    CHECK(realtime_race(match.state));
    CHECK_FALSE(realtime_keeps_turn(match.state));

    match.state.settings.logic_version = 500;
    CHECK_FALSE(realtime_active(match.state));
    CHECK_FALSE(realtime_race(match.state));
    CHECK(realtime_checksum(match.state) == 0);
    start(match, 1);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK_FALSE(realtime_plays(match.state, 2));
}

TEST_CASE("every team in play starts its turn with the holder's, and ends it with the holder's", "[realtime]") {
    TestMatch match = race();
    CHECK_FALSE(realtime_turn(match.state));
    start(match, 1);
    CHECK(realtime_turn(match.state));
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.state.data.frame.turn_team == 1u);

    for (std::uint32_t team = 1; team <= 3; ++team) {
        CHECK(match.team(team).block.has_turn == 1);
        CHECK(match.worm(team, 1).block.has_turn == 1u);
        CHECK(match.state.data.teams.teams[team - 1].active_worm == 1u);
        CHECK(realtime_plays(match.state, team));
    }

    CHECK(playing(match) == 0b110);
    CHECK(match.state.transient.active_teams.count == 3);
    CHECK_FALSE(realtime_plays(match.state, 4));
    CHECK_FALSE(realtime_plays(match.state, 7));

    end(match);
    CHECK(match.manager().turn.team == 0u);
    CHECK(playing(match) == 0);
    CHECK_FALSE(realtime_turn(match.state));

    for (std::uint32_t team = 1; team <= 3; ++team) {
        CHECK(match.team(team).block.has_turn == 0);
        CHECK(match.worm(team, 1).block.has_turn == 0u);
        CHECK(match.state.data.teams.teams[team - 1].active_worm == 0u);
        CHECK_FALSE(realtime_plays(match.state, team));
    }

    CHECK(match.state.transient.active_teams.count == 0);
}

TEST_CASE("the players of the teams the rule has in play", "[realtime]") {
    TestMatch match = teams({1, 1, 1, 1});
    enable_realtime(match.state, RealtimeRule{});
    auto& records = match.state.data.teams.teams;
    records[0].player = 0;
    records[1].player = 2;
    records[2].player = 40;  // past the bits
    records[3].player = 5;
    records[3].eliminated = 1;
    CHECK(realtime_players(match.state) == 0u);
    start(match, 1);
    CHECK(realtime_players(match.state) == 0b101u);
    records[2].player = -1;
    CHECK(realtime_players(match.state) == 0b101u);

    TestMatch plain = teams({1, 1});
    start(plain, 1);
    CHECK(realtime_players(plain.state) == 0u);
}

TEST_CASE("a team out, passive, or without worms or health does not play", "[realtime]") {
    TestMatch match = teams({1, 1, 1, 1, 0});
    enable_realtime(match.state, RealtimeRule{});
    match.state.data.teams.teams[1].eliminated = 1;
    match.state.settings.roster[2].passive = 1;
    match.record(4, 1).health = 0;
    start(match, 1);
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);
    CHECK(match.team(3).block.has_turn == 0);
    CHECK(match.team(4).block.has_turn == 0);
    CHECK(match.team(5).block.has_turn == 0);
}

TEST_CASE("while the worms are being placed the turns stay one team's", "[realtime]") {
    TestMatch match = race();
    match.state.data.teams.worm_awaiting_spawn = 1;
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    match.manager().turn.cursors.placing_worms = 1;
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);

    const std::int32_t before = turn.turn_time_left_ms;
    update(match);
    CHECK(turn.turn_time_left_ms < before);

    match.state.setup.map_width = 640;
    match.state.setup.map_height = 480;
    match.state.setup.has_border = true;
    match.state.data.frame.lowest_spawn_y = 400;
    turn.turn_time_left_ms = 0;
    update(match);
    CHECK(match.worm(1, 1).block.target_y == 399 * wh::math::Fixed::ONE_RAW);

    match.state.setup.weapons[1].starts_retreat = 1;
    tell(match, MessageId::WEAPON_PUT_AWAY, {1, 1, 1});
    CHECK(turn.retreat_active == 1u);

    end(match);
    match.state.data.teams.worm_awaiting_spawn = 0;
    match.record(1, 1).control_state = WormState::IDLE;
    turn.cursors.placing_worms = 0;
    start(match, 1);
    CHECK(playing(match) == 0b110);
    CHECK(match.team(2).block.has_turn == 1);
}

TEST_CASE("Select Worm restores only the firing team's worm choice in a race", "[realtime]") {
    TestMatch match = teams({2, 2, 2});
    enable_realtime(match.state, RealtimeRule{});
    TeamRecord& eliminated = match.state.data.teams.teams[2];
    eliminated.eliminated = 1;
    start(match, 1);
    REQUIRE(realtime_plays(match.state, 2));
    REQUIRE_FALSE(realtime_plays(match.state, 3));
    CHECK_FALSE(may_choose_worm(match.state, 1));
    CHECK_FALSE(may_choose_worm(match.state, 2));

    constexpr auto SELECT = std::to_underlying(Weapon::SELECT_WORM);
    tell(match, MessageId::WEAPON_USED, {3, 1, 0, 1, 1, 0, 0, SELECT});
    tell(match, MessageId::KEY_PRESSED, {3, 1});
    tell(match, MessageId::NEXT_WORM, {3});
    CHECK_FALSE(may_choose_worm(match.state, 3));
    CHECK(eliminated.active_worm == 0u);

    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, SELECT});
    CHECK(may_choose_worm(match.state, 1));
    CHECK_FALSE(may_choose_worm(match.state, 2));
    tell(match, MessageId::KEY_PRESSED, {1, 1});

    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, SELECT});
    CHECK_FALSE(may_choose_worm(match.state, 1));
    REQUIRE(may_choose_worm(match.state, 2));

    // A team still marked in play can lose its active worm before it switches.
    TeamRecord& peer = match.state.data.teams.teams[1];
    REQUIRE(peer.active_worm != 0u);
    peer.active_worm = 0;
    tell(match, MessageId::NEXT_WORM, {2});
    CHECK(peer.active_worm == 0u);
    CHECK(match.state.data.random.game_state != GameState::FAULT);
}

TEST_CASE("a team whose worm has gone from the tree stops the match before the others start", "[realtime]") {
    TestMatch match = race();
    match.state.objects.remove(match.worm_id(2, 1));
    start(match, 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(playing(match) == 0);
    CHECK(match.team(3).block.has_turn == 0);
}

TEST_CASE("a stopped match starts no other team", "[realtime]") {
    TestMatch match = race();
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) {
        manager.turn.team = 1;
        delivery.context().data.random.game_state = GameState::FAULT;
        start_realtime_turns(manager, delivery);
    });
    CHECK(playing(match) == 0);
    CHECK(match.team(2).block.has_turn == 0);
}

TEST_CASE("without a holder the rule starts nothing", "[realtime]") {
    TestMatch match = race();
    as_manager(match, [](Manager& manager, MatchDelivery& delivery) { start_realtime_turns(manager, delivery); });
    CHECK(playing(match) == 0);
}

TEST_CASE("each team takes its own keys in the same frame", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    tell(match, MessageId::WALK_LEFT, {2});
    tell(match, MessageId::WALK_RIGHT, {3});
    tell(match, MessageId::WALK_RIGHT, {1});
    CHECK(match.worm(2, 1).block.left_held == 1u);
    CHECK(match.worm(2, 1).block.right_held == 0u);
    CHECK(match.worm(3, 1).block.right_held == 1u);
    CHECK(match.worm(1, 1).block.right_held == 1u);
    CHECK(match.worm(1, 1).block.left_held == 0u);

    // Without the rule a key of a team that waits reaches no worm.
    TestMatch plain = teams({1, 1});
    start(plain, 1);
    tell(plain, MessageId::WALK_LEFT, {2});
    CHECK(plain.worm(2, 1).block.left_held == 0u);
}

TEST_CASE("the race runs no clock and its turn has no time to run out", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    turn.round_time_left_ms = 60000;
    match.state.data.frame.physics_countdown = 5;
    const std::int32_t time_left = turn.turn_time_left_ms;
    update(match);
    CHECK(turn.turn_time_left_ms == time_left);
    CHECK(turn.round_time_left_ms == 60000u);
    CHECK(match.state.data.frame.turn_time_ms == 0u);

    // A turn of no time left runs on, and a settled frame without damage
    // or a dead worm changes nothing.
    turn.turn_time_left_ms = 0;
    update(match);
    CHECK(turn.team == 1u);
    CHECK(turn.retreat_active == 0u);
    CHECK(playing(match) == 0b110);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(turn.team == 1u);
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(playing(match) == 0b110);
}

TEST_CASE("the race's turn goes on while the holder's worm is out of control or hurt", "[realtime]") {
    TestWorld match({1, 1, 1});
    match.state.settings.win_condition = WinCondition::LAST_ALLIANCE;
    enable_realtime(match.state, RealtimeRule{});
    EventListener listener{};
    listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
    match.state.objects.add(match.root, listener);
    match.place_worm(1, 1, 20, 20);
    match.state.setup.shapes[5] = wh::sim::testing::solid_shape(1, 1);
    match.state.data.handles.free_slots[0] = 9;
    match.state.data.handles.free_slot_count = 1;
    start(match, 1);
    match.manager().frame.team_count = 3;
    match.call(match.worm_id(1, 1), [&](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Worm>) {
            spend_health(object, 60, true, 1, delivery);
        }
    });
    match.state.data.frame.physics_countdown = 5;
    match.record(1, 1).control_state = WormState::FLYING;
    update(match);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.turn_end_phase == 0u);
    CHECK(playing(match) == 0b110);
    CHECK(match.record(1, 1).pending_damage == 60u);
    CHECK(match.worm(1, 1).block.damage_taken == 60);

    // Settled, damage shows and clears the pickup blocker without asking
    // for the turn's end or waiting for the standings panel.
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(match.record(1, 1).pending_damage == 0u);
    CHECK(match.worm(1, 1).block.damage_taken == 0);
    CHECK(match.worm(1, 1).block.health_popup_active == 1u);
    CHECK(match.manager().turn.reacted == 0u);
    CHECK(match.manager().turn.worm_turn_ended == 0u);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.team(2).block.has_turn == 1u);
    CHECK_FALSE(may_choose_worm(match.state, 0));
    CHECK_FALSE(may_choose_worm(match.state, 7));

    match.with_delivery([&](MatchDelivery& delivery) {
        CrateContents contents{};
        contents.drop_x = px(20);
        contents.drop_y = px(20);
        contents.kind = CrateKind::HEALTH;
        contents.health = 25;
        REQUIRE(spawn_crate(delivery, contents, CrateEntry::PARACHUTE) != NO_OBJECT);
    });
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        CHECK(collect_crate(match.worm(1, 1), delivery, nullptr) == CrateKind::HEALTH);
    });
    CHECK(match.record(1, 1).health == 65);
}

TEST_CASE("a racer without a valid active worm takes over with a spare", "[realtime]") {
    for (const std::uint32_t stale : {0u, 9u}) {
        CAPTURE(stale);
        TestMatch match = teams({1, 2, 1});
        enable_realtime(match.state, RealtimeRule{});
        start(match, 1);
        match.state.data.teams.teams[1].active_worm = stale;
        match.state.data.frame.physics_countdown = 0;
        update(match);
        CHECK(realtime_plays(match.state, 2));
        CHECK(match.team(2).block.has_turn == 1u);
        CHECK(match.state.data.teams.teams[1].active_worm == 1u);
        CHECK(match.manager().turn.team == 1u);
    }
}

TEST_CASE("a defeated worm collapses while the other racers keep their turns", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    match.manager().frame.team_count = 3;
    match.state.data.frame.physics_countdown = 0;
    match.record(2, 1).health = 0;
    update(match);
    CHECK(match.worm(2, 1).block.landing_kind == LandingKind::FALLEN);
    CHECK_FALSE(realtime_plays(match.state, 2));
    CHECK(match.team(2).block.has_turn == 0u);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.manager().turn.worm_turn_ended == 0u);
    CHECK(match.team(3).block.has_turn == 1u);
}

TEST_CASE("a racer takes over with a spare worm after drowning without restarting other turns", "[realtime]") {
    TestMatch match = teams({1, 4, 1});
    enable_realtime(match.state, RealtimeRule{});
    start(match, 1);
    REQUIRE(match.state.data.teams.teams[1].active_worm == 2u);
    REQUIRE_FALSE(may_choose_worm(match.state, 2));
    match.record(2, 2).health = 0;
    match.record(2, 2).control_state = WormState::DROWNING;
    match.state.objects.remove(match.worm_id(2, 2));
    // A drowning spare and a dead spare cannot take over.
    match.record(2, 1).control_state = WormState::DROWNING;
    match.record(2, 3).control_state = WormState::DEAD;

    const bool spare = GENERATE(true, false);
    if (!spare) {
        match.state.objects.remove(match.worm_id(2, 4));
    }

    match.state.data.frame.physics_countdown = 12;
    const auto holder_turns = match.team(1).block.turns_taken;
    const auto peer_turns = match.team(3).block.turns_taken;
    update(match);
    CHECK(match.manager().turn.team == 1u);
    CHECK(match.team(1).block.turns_taken == holder_turns);
    CHECK(match.team(3).block.turns_taken == peer_turns);
    CHECK(realtime_plays(match.state, 2) == spare);
    if (spare) {
        CHECK(match.state.data.teams.teams[1].active_worm == 4u);
        tell(match, MessageId::WALK_LEFT, {2});
        CHECK(match.worm(2, 4).block.left_held == 1u);
    } else {
        CHECK(match.team(2).block.has_turn == 0u);
        CHECK(match.state.data.teams.teams[1].active_worm == 0u);
    }
}

TEST_CASE("the race's turn ignores the end-turn key and a used weapon starts no retreat", "[realtime]") {
    TestMatch match = race();
    start(match, 1);
    ManagerTurnBlock& turn = match.manager().turn;
    tell(match, MessageId::END_TURN, {2});
    tell(match, MessageId::END_TURN, {1});
    CHECK(turn.team == 1u);

    // Message 73 from the holder and from another team, a weapon that ends
    // the turn; then 74, one that starts the retreat.
    WeaponDef& weapon = match.state.setup.weapons[1];
    weapon.ends_turn = 1;
    weapon.starts_retreat = 1;
    tell(match, MessageId::WEAPON_USED, {1, 1, 0, 1, 1, 0, 0, 1});
    tell(match, MessageId::WEAPON_USED, {2, 1, 0, 1, 1, 0, 0, 1});
    CHECK(turn.worm_turn_ended == 0u);
    CHECK(turn.fired == 0u);
    CHECK(turn.shot_ended_turn == 0u);
    tell(match, MessageId::WEAPON_PUT_AWAY, {2, 1, 1});
    CHECK(turn.retreat_active == 0u);
    CHECK(match.team(2).block.has_turn == 1);
}

TEST_CASE("the checksum adds the rule and the teams it started, and the reload keeps the rule", "[realtime]") {
    TestMatch match = race();
    const std::uint32_t before = realtime_checksum(match.state);
    const std::uint32_t whole = match_checksum(match.state);
    start(match, 1);
    CHECK(realtime_checksum(match.state) != before);
    CHECK(match_checksum(match.state) != whole);

    const StateImage snapshot = write_state(match.state);
    const RealtimeState kept = match.state.realtime.value();
    REQUIRE_FALSE(reload(match.state, snapshot).has_value());
    REQUIRE(match.state.realtime.has_value());
    CHECK(match.state.realtime.value() == kept);
}

TEST_CASE("a match without the rule's state is not realtime even at the WORMHEAD logic version", "[realtime]") {
    TestMatch match = teams({1, 1});
    match.state.settings.logic_version = WORMHEAD_LOGIC_VERSION;
    CHECK_FALSE(realtime_active(match.state));
    as_manager(match, [](Manager&, MatchDelivery& delivery) { end_realtime_turns(delivery); });
    CHECK_FALSE(match.state.realtime.has_value());
}

TEST_CASE("each team's generator is seeded apart from the match's and the others'", "[realtime]") {
    TestMatch match = teams({1, 1});
    match.state.data.random.match_random = 0x12345678;
    enable_realtime(match.state, RealtimeRule{});
    const RealtimeState& state = match.state.realtime.value();
    const std::set<std::uint32_t> seeds(state.team_random.begin(), state.team_random.end());
    CHECK(seeds.size() == REALTIME_TEAM_SLOTS);
    CHECK_FALSE(seeds.contains(0x12345678));

    TestMatch again = teams({1, 1});
    again.state.data.random.match_random = 0x12345678;
    enable_realtime(again.state, RealtimeRule{});
    CHECK(again.state.realtime.value() == state);
}

TEST_CASE("under the rule a team draws from its own generator, with the frame mixed in", "[realtime]") {
    TestMatch match = race();
    match.state.data.frame.frame = 7;
    const std::uint32_t seed = match.state.realtime.value().team_random[1];
    wh::math::MatchRandom expected(seed);
    const std::uint32_t value = expected.next(7);
    CHECK(draw_team_random(match.state, 2) == value);
    CHECK(match.state.realtime.value().team_random[1] == value);
    CHECK(match.state.data.random.match_random == 0u);

    // No team, or one past the six, draws from the match's generator.
    wh::math::MatchRandom shared(0);
    const std::uint32_t first = shared.next(7);
    CHECK(draw_team_random(match.state, 0) == first);
    CHECK(draw_team_random(match.state, 7) == shared.next(7));

    // Without the rule every team does.
    TestMatch plain = teams({1, 1});
    plain.state.data.frame.frame = 7;
    CHECK(draw_team_random(plain.state, 2) == first);
}

TEST_CASE("under the rule a worm fidgets the same whatever another team's worm draws", "[realtime]") {
    const auto alone = fidget(true, false);
    const auto after = fidget(true, true);
    CHECK(alone == after);
    // The match's own generator was left alone.
    CHECK(std::get<2>(alone) == 0u);

    // Without the rule the other worm's draws shift this one's.
    const auto plain_alone = fidget(false, false);
    const auto plain_after = fidget(false, true);
    CHECK(std::get<2>(plain_alone) != std::get<2>(plain_after));
    CHECK(std::get<0>(plain_alone) != std::get<0>(plain_after));
}

TEST_CASE("a racer's random worm choice and gun aim do not use another racer's draws", "[realtime]") {
    const auto play = [](bool other_acts) {
        TestMatch match = teams({2, 2});
        enable_realtime(match.state, RealtimeRule{});
        start(match, 1);
        match.state.data.frame.frame = 37;
        match.state.settings.worm_select = WormSelect::RANDOM;
        WeaponDef gun{};
        gun.aim_style = AimStyle::AIMED;
        gun.options = static_cast<std::int32_t>(FiringMode::GUNFIRE);
        change_weapon_settings<GunSettings>(gun, [](GunSettings& settings) { settings.wobble_degrees = 90; });
        for (std::uint32_t team = 1; team <= 2; ++team) {
            TeamBlock& block = match.team(team).block;
            block.worm_bag_count = 2;
            block.worm_bag[0] = 1;
            block.worm_bag[1] = 2;
            set_worm_choice(match.state, team, true);
        }

        if (other_acts) {
            tell(match, MessageId::NEXT_WORM, {2});
            const auto picked = match.state.data.teams.teams[1].active_worm;
            static_cast<void>(launch_aim(match.worm(2, picked), gun, match.state));
        }

        tell(match, MessageId::NEXT_WORM, {1});
        const auto picked = match.state.data.teams.teams[0].active_worm;
        const LaunchAim aim = launch_aim(match.worm(1, picked), gun, match.state);
        return std::tuple{picked, aim.dx.raw(), aim.dy.raw(), match.state.realtime.value().team_random[0]};
    };

    CHECK(play(true) == play(false));
}

TEST_CASE("the checksum follows each team's generator", "[realtime]") {
    TestMatch match = race();
    const std::uint32_t before = realtime_checksum(match.state);
    static_cast<void>(draw_team_random(match.state, 3));
    CHECK(realtime_checksum(match.state) != before);
}

TEST_CASE("a finish holds its left and top sides, not its right and bottom", "[realtime]") {
    constexpr FinishZone ZONE{.left = 10, .top = 20, .right = 30, .bottom = 40};
    CHECK(contains(ZONE, 10, 20));
    CHECK(contains(ZONE, 29, 39));
    CHECK_FALSE(contains(ZONE, 9, 20));
    CHECK_FALSE(contains(ZONE, 10, 19));
    CHECK_FALSE(contains(ZONE, 30, 20));
    CHECK_FALSE(contains(ZONE, 10, 40));
}

namespace {

// Three teams racing to a finish around x 300..400 (team 3's worm stands at
// 330, 500 and teams 1 and 2 left of it), in team 1's turn on frame 41.
TestMatch to_finish() {
    TestMatch match = teams({1, 1, 1});
    enable_realtime(match.state,
                    RealtimeRule{.mode = RealtimeMode::RACE,
                                 .finish = FinishZone{.left = 300, .top = 400, .right = 400, .bottom = 600}});
    start(match, 1);
    match.state.data.frame.frame = 41;
    return match;
}

void place(TestMatch& match, std::uint32_t team, std::int32_t x) {
    match.worm(team, 1).entity.block.x = wh::math::Fixed::from_int(x);
}

}  // namespace

TEST_CASE("the first team whose worm reaches the finish wins and the others are out", "[realtime]") {
    TestMatch match = to_finish();
    finish_race(match.state);
    const RealtimeState& state = match.state.realtime.value();
    CHECK(state.finished[2] == 42u);
    CHECK(state.finished[0] == 0u);
    CHECK(state.winner == 3u);
    CHECK(match.state.data.teams.teams[0].eliminated == 1);
    CHECK(match.state.data.teams.teams[1].eliminated == 1);
    CHECK(match.state.data.teams.teams[2].eliminated == 0);

    // The race is already decided, so there is no later finish.
    place(match, 1, 350);
    match.state.data.frame.frame = 60;
    finish_race(match.state);
    CHECK(state.finished[0] == 0u);
    CHECK(state.finished[2] == 42u);
    CHECK(state.winner == 3u);
}

TEST_CASE("teams that reach the finish on one frame are taken in team order", "[realtime]") {
    TestMatch match = to_finish();
    place(match, 2, 399);
    finish_race(match.state);
    CHECK(match.state.realtime.value().finished[1] == 42u);
    CHECK(match.state.realtime.value().finished[2] == 42u);
    CHECK(match.state.realtime.value().winner == 2u);
    CHECK(match.state.data.teams.teams[2].eliminated == 1);
}

TEST_CASE("only teams still competing can finish the race", "[realtime]") {
    TestMatch match = to_finish();
    const RealtimeState& state = match.state.realtime.value();
    SECTION("a passive team") { match.state.settings.roster[2].passive = 1; }

    SECTION("an eliminated team") { match.state.data.teams.teams[2].eliminated = 1; }

    SECTION("a team not given a simultaneous turn") { match.state.realtime.value().playing = 0b010; }

    finish_race(match.state);
    CHECK(state.finished[2] == 0u);
    CHECK(state.winner == 0u);
    CHECK(match.state.data.teams.teams[0].eliminated == 0u);

    place(match, 2, 350);
    finish_race(match.state);
    CHECK(state.finished[1] == 42u);
    CHECK(state.winner == 2u);
}

TEST_CASE("a dead, drowning or healthless worm does not finish", "[realtime]") {
    for (const auto& [state, health] :
         {std::pair{WormState::DEAD, 100}, std::pair{WormState::DROWNING, 100}, std::pair{WormState::IDLE, 0}}) {
        TestMatch match = to_finish();
        match.record(3, 1).control_state = state;
        match.record(3, 1).health = health;
        finish_race(match.state);
        CHECK(match.state.realtime.value().finished[2] == 0u);
        CHECK(match.state.realtime.value().winner == 0u);
        CHECK(match.state.data.teams.teams[0].eliminated == 0);
    }

    // A worm whose keys name no team or slot of the records does not either.
    TestMatch match = to_finish();
    match.worm(3, 1).block.slot = 9;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.slot = 1;
    match.worm(3, 1).block.team = 7;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.team = 3;
    match.worm(3, 1).block.slot = 0;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
    match.worm(3, 1).block.team = 0;
    finish_race(match.state);
    CHECK(match.state.realtime.value().winner == 0u);
}

TEST_CASE("without a finish, the race mode or the rule nobody finishes", "[realtime]") {
    TestMatch open = race();
    open.worm(3, 1).entity.block.x = wh::math::Fixed::from_int(350);
    finish_race(open.state);
    CHECK(open.state.realtime.value().winner == 0u);

    TestMatch other_mode = race();
    other_mode.state.realtime.value().rule.mode = static_cast<RealtimeMode>(1);
    CHECK_FALSE(realtime_race(other_mode.state));

    TestMatch plain = teams({1, 1, 1});
    finish_race(plain.state);
    CHECK_FALSE(plain.state.realtime.has_value());

    // A team whose finish was noted on an earlier frame is not noted again.
    TestMatch earlier = to_finish();
    earlier.state.data.frame.frame = 10;
    earlier.state.realtime.value().finished[2] = 5;
    finish_race(earlier.state);
    CHECK(earlier.state.realtime.value().finished[2] == 5u);
    CHECK(earlier.state.realtime.value().winner == 0u);

    // A worm removed from the tree, and a slot whose object has left, are
    // passed over.
    TestMatch gone = to_finish();
    gone.state.objects.remove(gone.worm_id(3, 1));
    REQUIRE(gone.state.world.entities.empty_slot(gone.worm_id(2, 1)));
    finish_race(gone.state);
    CHECK(gone.state.realtime.value().winner == 0u);
}

TEST_CASE("the manager's update notes the finish, and WA's round's end follows", "[realtime]") {
    TestMatch match = to_finish();
    const std::uint32_t before = realtime_checksum(match.state);
    match.state.data.frame.physics_countdown = 0;
    update(match);
    CHECK(match.state.realtime.value().winner == 3u);
    CHECK(realtime_checksum(match.state) != before);
    // One alliance stands: the turn ended for the round's end.
    CHECK(match.manager().turn.team == 0u);
    CHECK(playing(match) == 0);
    CHECK(standing_alliances(match.state) == 1);
}

TEST_CASE("reaching the race finish ends the round even when the scheme would play on", "[realtime]") {
    TestMatch match = to_finish();
    match.state.settings.win_condition = WinCondition::PLAYERS_SURVIVE;
    match.state.data.frame.physics_countdown = 0;
    REQUIRE_FALSE(round_over(match.manager(), match.state));
    update(match);
    CHECK(match.state.realtime.value().winner == 3u);
    CHECK(match.manager().turn.team == 0u);
    CHECK(round_over(match.manager(), match.state));
}

TEST_CASE("a race finish ends control before the physics countdown settles", "[realtime]") {
    TestMatch match = to_finish();
    match.state.data.frame.physics_countdown = 12;
    update(match);
    CHECK(match.state.realtime.value().winner == 3u);
    CHECK(match.state.data.frame.physics_countdown != 0);
    CHECK(match.manager().turn.team == 0u);
    CHECK(playing(match) == 0u);
    for (std::uint32_t team = 1; team <= 3; ++team) {
        CHECK(match.team(team).block.has_turn == 0u);
        tell(match, MessageId::WALK_LEFT, {static_cast<std::int32_t>(team)});
        CHECK(match.worm(team, 1).block.left_held == 0u);
    }
}

TEST_CASE("the rule's options compare", "[realtime]") {
    CHECK(RealtimeRule{} == RealtimeRule{.mode = RealtimeMode::RACE, .finish = {}});
    CHECK_FALSE(RealtimeRule{} == RealtimeRule{.mode = RealtimeMode::RACE, .finish = FinishZone{}});
    const FinishZone zone{.left = 1, .top = 2, .right = 3, .bottom = 4};
    CHECK(zone == FinishZone{.left = 1, .top = 2, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 0, .top = 2, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 0, .right = 3, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 2, .right = 0, .bottom = 4});
    CHECK_FALSE(zone == FinishZone{.left = 1, .top = 2, .right = 3, .bottom = 0});
    CHECK(RealtimeState{} == RealtimeState{});
    CHECK_FALSE(RealtimeState{.rule = {}, .playing = 1, .team_random = {}, .finished = {}, .winner = 0} ==
                RealtimeState{});
}
