// SPDX-License-Identifier: GPL-3.0-or-later
// A team object's handler: the messages a team keeps for itself and those it
// passes to its worm whose turn it is, its turn's start and end, its weapon
// choices, and the choice of its next worm.
#include <manager/lines.hh>
#include <match/handles.hh>
#include <teams/team_records.hh>
#include <weapons/traits.hh>
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/local_request.hh>
#include <wh/sim/events/sound.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string_view>
#include <utility>

using namespace wh::sim;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// Team `team` handles message `id` with these first payload words.
void send(TestMatch& match, std::uint32_t team, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    match.deliver(match.teams[team - 1], Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

template <typename Block>
bool unchanged(const Block& now, const Block& before) {
    using Bytes = std::array<std::byte, sizeof(Block)>;
    return std::bit_cast<Bytes>(now) == std::bit_cast<Bytes>(before);
}

// Team 1's alliance's weapons.
AllianceInventory& inventory(TestMatch& match) {
    return match.state.data.teams.inventories[static_cast<std::size_t>(alliance_of(match.state, 1))];
}

WeaponDef definition_with(AimStyle aim_style, std::int32_t kept, std::int32_t options = 0) {
    WeaponDef definition{};
    definition.aim_style = aim_style;
    definition.kept = kept;
    definition.options = options;
    return definition;
}

// A weapon that needs aiming: a dropped weapon whose shot homes, so it is
// aimed at a point.
WeaponDef aimed_def(std::int32_t kept) {
    WeaponDef definition = definition_with(AimStyle::PLACED, kept, 2);
    change_weapon_settings<LaunchSettings>(
        definition, [](LaunchSettings& launch) { launch.shots.first_shot.flight = Flight::HOMING; });
    return definition;
}

// A weapon aimed with a direction: a strike whose drops move across.
WeaponDef directed_def(std::int32_t kept) {
    WeaponDef definition = definition_with(AimStyle::TARGETED, kept);
    change_strike_settings(definition, [](AirStrikeWeapon& strike) { strike.drop_speed = 1; });
    return definition;
}

// Weapon kinds 1, 2, ... with these definitions and team 1's stock of each.
void arm(TestMatch& match, std::initializer_list<std::pair<WeaponDef, std::int32_t>> weapons) {
    std::size_t kind = 1;

    for (const auto& [definition, stock] : weapons) {
        match.state.setup.weapons[kind] = definition;
        inventory(match).counts[kind] = stock;
        ++kind;
    }
}

// The match generator's state after `draws` draws from `seed` on `frame`.
std::uint32_t after_draws(std::uint32_t seed, std::uint32_t frame, int draws) {
    wh::math::MatchRandom random(seed);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(frame);
    }

    return random.state();
}

// The lines waiting on the message board.
std::uint32_t board_lines(const MatchState& state) {
    const LineQueue& board = state.transient.lines;
    return (board.head + 20 - board.tail) % 20;
}

// Team 1 has the turn, with its first worm, and may choose its weapon.
TestMatch turn_of_team_1(std::initializer_list<int> worms_per_team) {
    TestMatch match(worms_per_team);
    Team& team = match.team(1);
    team.block.has_turn = 1;
    team.block.weapon_choice_open = 1;
    return match;
}

// The weapon team 1 keeps for its worm's next turn once the weapon in hand
// is done with (message WEAPON_PUT_AWAY). With nothing in hand (kind 0, which no scheme
// keeps) it is a fresh pick.
Weapon next_turn_weapon(TestMatch& match) {
    send(match, 1, MessageId::WEAPON_PUT_AWAY, {1});
    return match.team(1).block.reselect_weapon;
}

// Team 1 in the scheme's random worm order (worm select 2), its worm bag
// holding these worms.
TestMatch random_order(std::initializer_list<int> worms_per_team, std::initializer_list<std::int32_t> bag) {
    TestMatch match(worms_per_team);
    match.state.settings.worm_select = WormSelect::RANDOM;
    TeamBlock& block = match.team(1).block;
    block.worm_bag_count = 0;

    for (const std::int32_t worm : bag) {
        block.worm_bag[static_cast<std::size_t>(block.worm_bag_count++)] = worm;
    }

    return match;
}

}  // namespace

// The frame (message FRAME).

TEST_CASE("the worms take the frame before the team selects the weapon it asked for", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Team& team = match.team(1);
    team.block.reselect_weapon = Weapon::SHEEP_LAUNCHER;
    inventory(match).counts[5] = 2;
    // The worm keeps no weapon out, so its frame stops its turn running...
    match.record(1, 1).turn_running = 1;
    send(match, 1, MessageId::FRAME);
    CHECK(match.record(1, 1).turn_running == 0u);
    // ...and the team's request, message SELECT_WEAPON through the manager, selects it
    // for the team and its worm.
    CHECK(team.block.reselect_weapon == Weapon::NONE);
    CHECK(team.block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.worm(1, 1).block.weapon == 5u);
}

TEST_CASE("a weapon asked for waits while the worm's turn still runs", "[team]") {
    // No worm object, so no worm's frame ends the turn's running.
    TestMatch match({0});
    Team& team = match.team(1);
    team.block.worm = 1;
    team.block.has_turn = 1;
    team.block.weapon_choice_open = 1;
    team.block.reselect_weapon = Weapon::SHEEP_LAUNCHER;
    inventory(match).counts[5] = 2;
    match.record(1, 1).turn_running = 1;
    send(match, 1, MessageId::FRAME);
    CHECK(team.block.reselect_weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(team.block.weapon == Weapon::NONE);
}

TEST_CASE("a weapon asked for is forgotten outside the turn, while reselection is blocked, or with none left",
          "[team]") {
    struct Case {
        std::int32_t has_turn;
        std::int32_t blocked;
        std::int32_t stock;
    };

    for (const Case test : {Case{0, 0, 1}, Case{1, 1, 1}, Case{1, 0, 0}}) {
        TestMatch match({0});
        Team& team = match.team(1);
        team.block.worm = 1;
        team.block.has_turn = test.has_turn;
        team.block.reselect_blocked = test.blocked;
        team.block.weapon_choice_open = 1;
        team.block.reselect_weapon = Weapon::SHEEP_LAUNCHER;
        inventory(match).counts[5] = test.stock;
        send(match, 1, MessageId::FRAME);
        CHECK(team.block.reselect_weapon == Weapon::NONE);
        CHECK(team.block.weapon == Weapon::NONE);
    }
}

TEST_CASE("the wait before the turn counts down 20 ms a frame, then frees the turn's timer", "[team]") {
    TestMatch match({0});
    Team& team = match.team(1);
    team.block.ready_countdown_ms = 40;
    match.manager().turn.timer_frozen = 1;
    send(match, 1, MessageId::FRAME);
    CHECK(team.block.ready_countdown_ms == 20);
    CHECK(team.block.previous_ready_countdown_ms == 20);
    CHECK(match.manager().turn.timer_frozen == 1u);
    send(match, 1, MessageId::FRAME);
    CHECK(team.block.ready_countdown_ms == 0);
    CHECK(team.block.previous_ready_countdown_ms == 20);
    // Message TEAM_READY to the manager.
    CHECK(match.manager().turn.timer_frozen == 0u);
    match.manager().turn.timer_frozen = 1;
    send(match, 1, MessageId::FRAME);
    CHECK(match.manager().turn.timer_frozen == 1u);
}

// What the team passes by.

TEST_CASE("drawing, the local input and the network's readiness change nothing in the team or its worms", "[team]") {
    for (const MessageId id : {MessageId::RENDER, MessageId::PRODUCE_INPUT, MessageId::PRESENTATION,
                               MessageId::AIM_POSITION, MessageId::POINTER_MOVED, MessageId::DISPLAY_FRAME}) {
        TestMatch match = turn_of_team_1({1});
        const TeamBlock team_before = match.team(1).block;
        const WormBlock worm_before = match.worm(1, 1).block;
        send(match, 1, id, {1, 1});
        CHECK(unchanged(match.team(1).block, team_before));
        CHECK(unchanged(match.worm(1, 1).block, worm_before));
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("a message the team does not keep goes on to all its worms", "[team]") {
    TestMatch match({2, 1});
    // Message LOCK_FACING locks a worm's facing; its first word names no team.
    send(match, 1, MessageId::LOCK_FACING, {2});
    CHECK(match.worm(1, 1).block.facing_locked == 1u);
    CHECK(match.worm(1, 2).block.facing_locked == 1u);
    CHECK(match.worm(2, 1).block.facing_locked == 0u);
}

TEST_CASE("the team keeps its own 18, and its own 19 when it is a direction or the logic predates -1", "[team]") {
    TestMatch match({1, 1});
    const TeamUnhashed& unhashed = match.team(1).unhashed;
    send(match, 1, MessageId::SET_TARGET_HANDLE, {1, 7});
    CHECK(unhashed.target_handle == 7);
    send(match, 1, MessageId::SET_TARGET_HANDLE, {2, 9});
    CHECK(unhashed.target_handle == 7);
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, -1});
    CHECK(unhashed.cursor_way == -1);
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, 1});
    CHECK(unhashed.cursor_way == 1);
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, 5});
    CHECK(unhashed.cursor_way == 1);
    send(match, 1, MessageId::SET_CURSOR_WAY, {2, -1});
    CHECK(unhashed.cursor_way == 1);
    match.state.settings.logic_version = -2;
    send(match, 1, MessageId::SET_CURSOR_WAY, {1, 5});
    CHECK(unhashed.cursor_way == 5);
}

// The keys (messages ARM_POSITION_LOCK, CAPTURE_POSITION_LOCK and WALK_LEFT to FIRE_RELEASED).

TEST_CASE("a key reaches the team's worm whose turn it is, and no other", "[team]") {
    TestMatch match = turn_of_team_1({2});
    match.team(1).block.worm = 2;
    send(match, 1, MessageId::FACE_LEFT, {1});
    CHECK(match.worm(1, 2).block.facing == -1);
    CHECK(match.worm(1, 1).block.facing == 1);
}

TEST_CASE("each key reaches the worm as itself", "[team]") {
    TestMatch match = turn_of_team_1({1});
    const Worm& worm = match.worm(1, 1);

    for (const MessageId id :
         {MessageId::WALK_LEFT, MessageId::WALK_RIGHT, MessageId::AIM_UP, MessageId::AIM_DOWN, MessageId::FACE_LEFT}) {
        send(match, 1, id, {1});
    }

    CHECK(worm.block.left_held == 1u);
    CHECK(worm.block.right_held == 1u);
    CHECK(worm.block.up_held == 1u);
    CHECK(worm.block.down_held == 1u);
    CHECK(worm.block.facing == -1);
    send(match, 1, MessageId::FACE_RIGHT, {1});
    CHECK(worm.block.facing == 1);
    // The jump keys wind a standing worm up for a jump forward (JUMP) or back
    // (BACKFLIP).
    send(match, 1, MessageId::JUMP, {1});
    CHECK(state_of(worm) == WormState::JUMP_WIND_UP);
    CHECK(worm.block.jump_direction == 1);
    TestMatch backward = turn_of_team_1({1});
    send(backward, 1, MessageId::BACKFLIP, {1});
    CHECK(state_of(backward.worm(1, 1)) == WormState::JUMP_WIND_UP);
    CHECK(backward.worm(1, 1).block.jump_direction == 0);
}

TEST_CASE("keys reach no worm for another team, once the team's worm is done, or outside its turn", "[team]") {
    struct Case {
        std::int32_t team_word;
        std::int32_t worm_done;
        std::int32_t has_turn;
    };

    for (const Case test : {Case{2, 0, 1}, Case{1, 1, 1}, Case{1, 0, 0}}) {
        TestMatch match({1, 1});
        Team& team = match.team(1);
        team.block.worm_done = test.worm_done;
        team.block.has_turn = test.has_turn;
        send(match, 1, MessageId::FACE_LEFT, {test.team_word});
        CHECK(match.worm(1, 1).block.facing == 1);
    }
}

TEST_CASE("key 38 clears the computer's flag and remembers a pending weapon effect", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Team& team = match.team(1);
    team.block.computer_turn = 1;
    // The fire key reaches the worm, which it brings out of state PNEUMATIC_DRILL.
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::PNEUMATIC_DRILL);
    send(match, 1, MessageId::FIRE, {1});
    CHECK(team.block.computer_turn == 0);
    CHECK(team.unhashed.mark_kept == 0);
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
    team.unhashed.marked = 1;
    send(match, 1, MessageId::FIRE, {1});
    CHECK(team.unhashed.mark_kept == 1);
    // Key 39 reaches the worm the same way, which lets go of its charge, and
    // clears nothing.
    TestMatch other = turn_of_team_1({1});
    arm(other, {{definition_with(AimStyle::AIMED, 0, 3), 1}});
    other.team(1).block.computer_turn = 1;
    Worm& worm = other.worm(1, 1);
    worm.block.weapon = 1;
    worm.block.active = 1;
    worm.entity.block.state = std::to_underlying(WormState::CHARGING);
    send(other, 1, MessageId::FIRE_RELEASED, {1});
    CHECK(other.team(1).block.computer_turn == 1);
    CHECK(state_of(worm) == WormState::FIRING);
}

TEST_CASE("from logic version -1 the position lock goes to the turn's worm like a key", "[team]") {
    TestMatch match = turn_of_team_1({2});
    const Worm& worm = match.worm(1, 1);
    send(match, 1, MessageId::ARM_POSITION_LOCK, {1});
    CHECK(worm.block.position_lock_state == PositionLock::ARMED);
    CHECK(match.worm(1, 2).block.position_lock_state == PositionLock::OFF);
    // 27 makes the armed lock take hold where the worm is.
    send(match, 1, MessageId::CAPTURE_POSITION_LOCK, {1});
    CHECK(worm.block.position_lock_state == PositionLock::HOLDING);
    CHECK(worm.block.position_lock_x == worm.entity.block.x.raw());
    // Outside the turn it reaches no worm.
    match.team(1).block.has_turn = 0;
    send(match, 1, MessageId::ARM_POSITION_LOCK, {1});
    CHECK(worm.block.position_lock_state == PositionLock::HOLDING);
}

TEST_CASE("before logic version -1 the position lock reaches every worm of the team, turn or not", "[team]") {
    TestMatch match({2});
    match.state.settings.logic_version = -2;
    send(match, 1, MessageId::ARM_POSITION_LOCK, {2});
    CHECK(match.worm(1, 1).block.position_lock_state == PositionLock::ARMED);
    CHECK(match.worm(1, 2).block.position_lock_state == PositionLock::ARMED);
    send(match, 1, MessageId::CAPTURE_POSITION_LOCK, {2});
    CHECK(match.worm(1, 1).block.position_lock_state == PositionLock::HOLDING);
    CHECK(match.worm(1, 2).block.position_lock_state == PositionLock::HOLDING);
}

// Messages for the whole team.

TEST_CASE("message SWIM for the team sets all its worms swimming", "[team]") {
    TestMatch match({2});
    send(match, 1, MessageId::SWIM, {2});
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
    send(match, 1, MessageId::SWIM, {1});
    CHECK(state_of(match.worm(1, 1)) == WormState::SWIMMING);
    CHECK(state_of(match.worm(1, 2)) == WormState::SWIMMING);
}

TEST_CASE("an owed Detonate is queued for the team's input only while it has the turn", "[team]") {
    TestMatch match({1, 1});
    match.team(1).block.has_turn = 1;
    send(match, 2, MessageId::DETONATE_OWED, {2});
    CHECK(match.events.told<DetonateQueued>().empty());
    send(match, 1, MessageId::DETONATE_OWED, {2});
    CHECK(match.events.told<DetonateQueued>().empty());
    send(match, 1, MessageId::DETONATE_OWED, {1});
    const auto queued = match.events.told<DetonateQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].team == 1);
}

TEST_CASE("a team that surrenders is out; from logic version 245 its worms hear 42 first", "[team]") {
    for (const std::int32_t version : {245, 244}) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
        send(match, 1, MessageId::SURRENDER, {2});
        CHECK(match.state.data.teams.teams[0].eliminated == 0u);
        send(match, 1, MessageId::SURRENDER, {1});
        CHECK(match.state.data.teams.teams[0].eliminated == 1u);
        // 42 brings a swimming worm out of the water; 43 alone does not.
        CHECK(state_of(worm) == (version >= 245 ? WormState::IDLE : WormState::SWIMMING));
    }
}

TEST_CASE("weapon keys reach the worms while the team's worm may act", "[team]") {
    // The fuse, the count and the bounce of worm 1's weapon.
    for (const MessageId id : {MessageId::SET_FUSE, MessageId::SET_COUNT, MessageId::SET_BOUNCE}) {
        TestMatch match = turn_of_team_1({1});
        arm(match, {{definition_with(AimStyle::AIMED, 0, 3), 9}});
        Worm& worm = match.worm(1, 1);
        worm.block.weapon = 1;
        send(match, 1, id, {1, 1, 3});
        const std::int32_t setting = id == MessageId::SET_FUSE    ? worm.block.fuse_setting
                                     : id == MessageId::SET_COUNT ? worm.block.count_setting
                                                                  : std::to_underlying(worm.block.bounce_setting);
        CHECK(setting == 3);
    }
}

TEST_CASE("weapon keys stop for another team, outside the turn, once the worm is done or while its turn runs",
          "[team]") {
    struct Case {
        std::int32_t team_word;
        std::int32_t has_turn;
        std::int32_t worm_done;
        std::uint32_t turn_running;
    };

    for (const Case test : {Case{2, 1, 0, 0}, Case{1, 0, 0, 0}, Case{1, 1, 1, 0}, Case{1, 1, 0, 1}}) {
        TestMatch match({1, 1});
        arm(match, {{definition_with(AimStyle::AIMED, 0, 3), 9}});
        match.worm(1, 1).block.weapon = 1;
        Team& team = match.team(1);
        team.block.has_turn = test.has_turn;
        team.block.worm_done = test.worm_done;
        match.record(1, 1).turn_running = test.turn_running;
        send(match, 1, MessageId::SET_FUSE, {test.team_word, 1, 3});
        CHECK(match.worm(1, 1).block.fuse_setting == 0);
    }
}

TEST_CASE("the Teleport's target moves to where the worm fits before the worm takes it", "[team]") {
    TestMatch match = turn_of_team_1({2});
    match.team(1).block.weapon = Weapon::TELEPORT;
    Worm& worm = match.worm(1, 1);
    worm.block.has_turn = 1;
    // x 300 and y 200 packed in word 2, the direction 1 and the handle 1.
    send(match, 1, MessageId::SET_TARGET, {1, 1, (200 << 16) | 300, 1, 1});
    CHECK(worm.block.target_x == 300 << 16);
    CHECK(worm.block.target_y == 200 << 16);
    CHECK(match.state.unported.parts.empty());
    // It sparkles there, in the team's colour.
    REQUIRE(match.events.told<TargetSparkled>().size() == 1);
    CHECK(match.events.told<TargetSparkled>()[0] == TargetSparkled{.x = wh::math::Fixed::from_int(300),
                                                                   .y = wh::math::Fixed::from_int(200),
                                                                   .colour = match.team(1).block.speech_bank});

    // Where the worm does not fit (below the lowest place, 1000) the target
    // goes on as it was.
    send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 1, 1});
    CHECK(worm.block.target_x == 310 << 16);
    CHECK(worm.block.target_y == 1000 << 16);
    CHECK(match.events.told<TargetSparkled>().size() == 1);  // none there
}

TEST_CASE("a target for no weapon or the Donkey goes on unchecked; another weapon's is kept by the team", "[team]") {
    for (const Weapon weapon : {Weapon::NONE, Weapon::DONKEY}) {
        CAPTURE(std::to_underlying(weapon));
        TestMatch match = turn_of_team_1({2});
        match.team(1).block.weapon = weapon;
        match.worm(1, 1).block.has_turn = 1;
        send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 1, 1});
        CHECK(match.worm(1, 1).block.target_y == 1000 << 16);
        CHECK(match.team(1).unhashed.marked == 0);
        CHECK(match.events.told<TargetSparkled>().size() == 1);
    }

    TestMatch kept = turn_of_team_1({2});
    Team& team = kept.team(1);
    team.block.weapon = Weapon::SHEEP_LAUNCHER;
    team.unhashed.mark_kept = 1;
    kept.worm(1, 1).block.has_turn = 1;
    send(kept, 1, MessageId::SET_TARGET, {1, 1, static_cast<std::int32_t>(0xFFEC012Cu), 1, 1});
    CHECK(team.unhashed.mark_x == 300 << 16);
    CHECK(team.unhashed.mark_y == -20 * 0x10000);
    CHECK(team.unhashed.marked == 1);
    CHECK(team.unhashed.mark_kept == 0);
    CHECK(kept.worm(1, 1).block.target_x == 300 << 16);
    CHECK(kept.events.told<TargetSparkled>().empty());
}

TEST_CASE("an invisible team's target is checked where the team is seen, like any other", "[team]") {
    // Seen: in a played recording, with no participants, or on a slot the
    // local player's teams share (by the player's slots before logic 131).
    // A team without a player is seen only in a played recording.
    struct Case {
        bool playback;
        std::uint8_t participants;
        std::uint8_t local_slot;
        std::int32_t version;
        bool seen;
        std::int8_t player = 1;
    };

    const auto target_after = [](const Case& test, bool invisible) {
        TestMatch match = turn_of_team_1({2, 1});
        Settings& settings = match.state.settings;
        settings.logic_version = test.version;
        settings.plays_recording = test.playback;
        settings.participant_count = test.participants;
        settings.roster[0].player = test.player;
        settings.roster[0].speech_bank = 0;
        settings.roster[1].player = 0;
        settings.roster[1].speech_bank = test.local_slot;
        settings.local_player = 0;
        // The Teleport's check places the cursor.
        match.team(1).block.weapon = Weapon::TELEPORT;
        match.state.data.teams.teams[0].flags = invisible ? 8U : 0U;
        match.worm(1, 1).block.has_turn = 1;
        send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 1, 1});
        return match.events.told<CursorPlaced>().size();
    };

    for (const Case test : {Case{true, 2, 1, 400, true}, Case{false, 0, 1, 400, true}, Case{false, 2, 0, 400, true},
                            Case{false, 2, 1, 400, false}, Case{false, 2, 1, 130, false},
                            Case{true, 2, 0, 400, true, -1}, Case{false, 2, 0, 400, false, -1}}) {
        CAPTURE(test.playback, test.participants, test.local_slot, test.version, test.player);
        CHECK((target_after(test, true) == target_after(test, false)) == test.seen);
    }
}

TEST_CASE("a target is not checked below logic version -1, without the worm, or for an invisible team unseen",
          "[team]") {
    struct Case {
        std::int32_t version;
        bool invisible;
    };

    for (const Case test : {Case{-2, false}, Case{400, true}}) {
        CAPTURE(test.version, test.invisible);
        TestMatch match = turn_of_team_1({2, 1});
        match.state.settings.logic_version = test.version;
        match.team(1).block.weapon = Weapon::TELEPORT;

        if (test.invisible) {
            // This machine plays player 0, on another slot than team 1's.
            match.state.data.teams.teams[0].flags = 8;
            match.state.settings.participant_count = 2;
            match.state.settings.roster[0].player = 1;
            match.state.settings.roster[0].speech_bank = 0;
            match.state.settings.roster[1].player = 0;
            match.state.settings.roster[1].speech_bank = 1;
            match.state.settings.local_player = 0;
        }

        match.worm(1, 1).block.has_turn = 1;
        send(match, 1, MessageId::SET_TARGET, {1, 1, (1000 << 16) | 310, 1, 1});
        CHECK(match.state.unported.parts.empty());
        // Unchecked, the worm takes the target as sent; only the old
        // version's sparkles.
        CHECK(match.worm(1, 1).block.target_y == 1000 << 16);
        CHECK(match.events.told<TargetSparkled>().size() == (test.invisible ? 0U : 1U));
    }

    // The worm the team asks for is its second, which there is none of.
    TestMatch alone = turn_of_team_1({1});
    alone.team(1).block.weapon = Weapon::TELEPORT;
    alone.team(1).block.worm = 2;
    send(alone, 1, MessageId::SET_TARGET, {1, 2, (1000 << 16) | 310, 1, 1});
    CHECK(alone.state.unported.parts.empty());
    CHECK(alone.events.told<TargetSparkled>().empty());
}

TEST_CASE("a girder's target goes to the worm as sent; where it does not fit the cursor stays up from logic 469",
          "[team]") {
    struct Case {
        Weapon weapon;
        std::int32_t version;
        std::int32_t handle;
        bool released;
    };

    for (const Case test : {Case{Weapon::GIRDER, 469, 1, false}, Case{Weapon::BRIDGEKIT, 469, 1, false},
                            Case{Weapon::GIRDER, 468, 1, true}, Case{Weapon::GIRDER, 469, 0, true},
                            Case{Weapon::BRIDGEKIT, 469, 0, true}, Case{Weapon::GIRDER, 32, 0, true}}) {
        CAPTURE(std::to_underlying(test.weapon), test.version, test.handle);
        TestMatch match = turn_of_team_1({2});
        match.state.settings.logic_version = test.version;
        match.team(1).block.weapon = test.weapon;
        match.worm(1, 1).block.has_turn = 1;
        send(match, 1, MessageId::SET_TARGET, {1, 1, (200 << 16) | 300, 1, test.handle});

        if (test.handle != 0) {
            CHECK(match.worm(1, 1).block.target_y == 200 << 16);
        }

        // The test's game data gives no girder picture: no girder fits.
        CHECK(noted(match.state, "a target image the game data did not give") ==
              (test.handle != 0 || test.version < 33));
        CHECK((match.events.told<CursorReleased>().size() == 1) == test.released);
        CHECK(match.events.told<TargetSparkled>().empty());
        // Kept up, the cursor beeps where it is, at priority 8, nobody's.
        const SoundStarted beep{.sound = wh::ids::EffectSample::WARNING_BEEP,
                                .priority = 8,
                                .source = SoundSource{.from = Heard::CURSOR,
                                                      .x = match.state.transient.cursor.x,
                                                      .y = match.state.transient.cursor.y},
                                .slot = NO_SLOT};
        CHECK(std::ranges::count(match.events.told<SoundStarted>(), beep) == (test.released ? 0 : 1));
    }
}

TEST_CASE("a target for another team or worm, outside the turn or once the worm is done stays with the team",
          "[team]") {
    struct Case {
        std::int32_t team_word;
        std::int32_t worm_word;
        std::int32_t has_turn;
        std::int32_t worm_done;
    };

    for (const Case test : {Case{2, 1, 1, 0}, Case{1, 2, 1, 0}, Case{1, 1, 0, 0}, Case{1, 1, 1, 1}}) {
        TestMatch match({2, 1});
        Team& team = match.team(1);
        team.block.has_turn = test.has_turn;
        team.block.worm_done = test.worm_done;
        team.block.weapon = Weapon::SHEEP_LAUNCHER;
        match.worm(1, 1).block.has_turn = 1;
        send(match, 1, MessageId::SET_TARGET, {test.team_word, test.worm_word, (200 << 16) | 300, 1, 1});
        CHECK(team.unhashed.marked == 0);
        CHECK(match.worm(1, 1).block.target_x == 0);
    }
}

// The weapon choice (messages SELECT_WEAPON and WEAPON_SCAN).

TEST_CASE("the team takes the weapon chosen in its turn, and the worm named keeps a kept one", "[team]") {
    TestMatch match = turn_of_team_1({2});
    match.state.setup.weapons[5] = aimed_def(1);
    inventory(match).counts[5] = 1;
    Team& team = match.team(1);
    team.block.crate_pinged = 1;
    team.unhashed.marked = 1;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 2, 5});
    CHECK(team.block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.record(1, 2).kept_weapon == 5u);
    CHECK(match.record(1, 1).kept_weapon == 0u);
    CHECK(team.block.crate_pinged == 0);
    CHECK(team.unhashed.marked == 0);
    // The weapon's traits, read from its definition: it is aimed at a point.
    CHECK(team.transient.weapon_traits == weapon_traits(match.state.setup.weapons[5]));
    CHECK(team.transient.weapon_traits.aims_at_point == 1);
    // The choice goes on to the worms, and the worm named takes it.
    CHECK(match.worm(1, 2).block.weapon == 5u);
    CHECK(match.worm(1, 1).block.weapon == 0u);
}

TEST_CASE("a weapon not kept leaves the worms' kept weapons; a busy team keeps its pending effect", "[team]") {
    TestMatch match = turn_of_team_1({1});
    match.state.setup.weapons[6] = definition_with(AimStyle::AIMED, 0);
    inventory(match).counts[6] = 1;
    match.record(1, 1).kept_weapon = 9;
    Team& team = match.team(1);
    team.block.busy = 1;
    team.unhashed.marked = 1;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 6});
    CHECK(team.block.weapon == Weapon::GRENADE);
    CHECK(match.record(1, 1).kept_weapon == 9u);
    CHECK(team.unhashed.marked == 1);
}

TEST_CASE("a kept weapon's owner must be one of the eight worm slots", "[team]") {
    for (const std::int32_t owner : {0, 9}) {
        TestMatch match = turn_of_team_1({1});
        match.state.setup.weapons[5] = definition_with(AimStyle::AIMED, 1);
        inventory(match).counts[5] = 1;
        send(match, 1, MessageId::SELECT_WEAPON, {1, owner, 5});
        CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);

        for (std::uint32_t slot = 1; slot <= 8; ++slot) {
            CHECK(match.record(1, slot).kept_weapon == 0u);
        }
    }
}

TEST_CASE("during a replay a chosen weapon's traits and the pending effect are left as they are", "[team]") {
    TestMatch match = turn_of_team_1({1});
    match.state.setup.weapons[5] = aimed_def(0);
    inventory(match).counts[5] = 1;
    match.state.transient.sync.replaying = 1;
    Team& team = match.team(1);
    team.unhashed.marked = 1;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
    CHECK(team.block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(team.transient.weapon_traits == WeaponTraits{});
    CHECK(team.unhashed.marked == 1);
    CHECK(match.worm(1, 1).block.weapon == 5u);
}

TEST_CASE("the aim message records the weapon aimed with and goes no further", "[team]") {
    TestMatch match = turn_of_team_1({1});
    inventory(match).counts[5] = 1;
    send(match, 1, MessageId::WEAPON_SCAN, {1, 1, 5});
    CHECK(match.team(1).transient.aim_weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.worm(1, 1).block.weapon == 0u);
}

TEST_CASE("a weapon is chosen only with the choice open, except before logic version -1, and in the turn", "[team]") {
    TestMatch match = turn_of_team_1({1});
    inventory(match).counts[5] = 1;
    match.team(1).block.weapon_choice_open = 0;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    match.state.settings.logic_version = -2;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);

    TestMatch waiting = turn_of_team_1({1});
    inventory(waiting).counts[5] = 1;
    waiting.team(1).block.has_turn = 0;
    send(waiting, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
    CHECK(waiting.team(1).block.weapon == Weapon::NONE);
    // Another team's choice is not this team's.
    waiting.team(1).block.has_turn = 1;
    send(waiting, 1, MessageId::SELECT_WEAPON, {2, 1, 5});
    CHECK(waiting.team(1).block.weapon == Weapon::NONE);
}

TEST_CASE("a worm waiting to be placed may choose only the placement weapon", "[team]") {
    TestMatch match = turn_of_team_1({1});
    match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
    inventory(match).counts[5] = 1;
    inventory(match).counts[weapon_index(Weapon::TELEPORT)] = 1;
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    send(match, 1, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(Weapon::TELEPORT)});
    CHECK(match.team(1).block.weapon == Weapon::TELEPORT);
}

TEST_CASE("from logic version 484 the retreat and sudden-death amounts, 67 to 70, are not weapons to choose",
          "[team]") {
    struct Case {
        std::int32_t version;
        Weapon weapon;
        bool chosen;
    };

    // 71 passes this rule and is past the table.
    for (const Case test : {Case{484, Weapon::DAMAGEX2, false}, Case{484, Weapon::CRATE_SHOWER, false},
                            Case{484, Weapon::INVISIBILITY, true}, Case{483, Weapon::DAMAGEX2, true},
                            Case{484, static_cast<Weapon>(71), false}}) {
        TestMatch match = turn_of_team_1({1});
        match.state.settings.logic_version = test.version;

        for (const std::size_t weapon : {66u, 67u, 70u}) {
            inventory(match).counts[weapon] = 1;
        }

        send(match, 1, MessageId::SELECT_WEAPON, {1, 1, std::to_underlying(test.weapon)});
        CHECK((match.team(1).block.weapon == test.weapon) == test.chosen);
    }
}

TEST_CASE("a worm done or still running its turn chooses nothing, nor is a weapon past the table or out of stock",
          "[team]") {
    struct Case {
        std::int32_t worm_done;
        std::uint32_t turn_running;
        std::int32_t weapon;
    };

    for (const Case test : {Case{1, 0, 5}, Case{0, 1, 5}, Case{0, 0, -1}, Case{0, 0, 71}, Case{0, 0, 6}}) {
        TestMatch match = turn_of_team_1({1});
        inventory(match).counts[5] = 1;
        match.team(1).block.worm_done = test.worm_done;
        match.record(1, 1).turn_running = test.turn_running;
        send(match, 1, MessageId::SELECT_WEAPON, {1, 1, test.weapon});
        CHECK(match.team(1).block.weapon == Weapon::NONE);
    }
}

TEST_CASE("a choice for a turn's worm that is gone stops the match, except under logic versions 26 to 28", "[team]") {
    for (const std::int32_t version : {400, 25, 27}) {
        TestMatch match = turn_of_team_1({1});
        match.state.settings.logic_version = version;
        match.team(1).block.worm = 2;
        inventory(match).counts[5] = 1;
        send(match, 1, MessageId::SELECT_WEAPON, {1, 2, 5});
        const bool asks_the_worm = version != 27;
        CHECK(match.state.data.random.game_state == (asks_the_worm ? GameState::FAULT : GameState::PLAYING));
        CHECK(match.team(1).block.weapon == (asks_the_worm ? Weapon::NONE : Weapon::SHEEP_LAUNCHER));
    }
}

TEST_CASE("a worm in the middle of a weapon move turns the choice down", "[team]") {
    // From logic version 29 a worm with its 0x250 flag set is not held back.
    struct Case {
        std::int32_t version;
        std::int32_t moving;
        std::int32_t flag_250;
        bool chosen;
    };

    for (const Case test : {Case{400, 1, 0, false}, Case{400, 1, 1, true}, Case{25, 1, 1, false}}) {
        TestMatch match = turn_of_team_1({1});
        match.state.settings.logic_version = test.version;
        Worm& worm = match.worm(1, 1);
        worm.block.rope_flying = test.moving;
        worm.block.rope_used = test.flag_250;
        inventory(match).counts[5] = 1;
        send(match, 1, MessageId::SELECT_WEAPON, {1, 1, 5});
        CHECK((match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER) == test.chosen);
    }
}

// The turn's start (message TURN_STARTS).

TEST_CASE("a team's turn starts: it counts, its worm hears it and the timer waits for the team", "[team]") {
    TestMatch match({2, 1});
    match.state.settings.ready_seconds = 3;
    Team& team = match.team(1);
    team.unhashed.marked = 1;
    Worm& swimmer = match.worm(1, 2);
    swimmer.entity.block.state = std::to_underlying(WormState::SWIMMING);
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(team.block.has_turn == 1);
    CHECK(team.block.weapon_choice_open == 1);
    CHECK(team.block.turns_taken == 1);
    CHECK(match.state.data.alliance_turns[0] == 1);
    CHECK(team.unhashed.target_handle == 1);
    CHECK(team.unhashed.marked == 0);
    // Its worms hear 42 first, which brings a swimming worm out of the water.
    CHECK(state_of(swimmer) == WormState::IDLE);
    // The worm whose turn it is hears 52.
    CHECK(match.worm(1, 1).block.has_turn == 1u);
    CHECK(swimmer.block.has_turn == 0u);
    CHECK(match.state.data.teams.teams[0].active_worm == 1u);
    // Message WAIT: the manager's timer stands still while the team waits.
    CHECK(match.manager().turn.timer_frozen == 1u);
    CHECK(team.block.ready_countdown_ms == 3000);
}

TEST_CASE("every worm of the team is touched at its turn's start", "[team]") {
    TestMatch match({2});
    HandleRegistry& registry = match.state.data.handles;
    // Worm 2's slot 4 is older than another entity's slot 9.
    registry.free_slots[0] = 9;
    registry.free_slots[1] = 4;
    registry.free_slot_count = 2;

    for (int entity = 0; entity < 2; ++entity) {
        touch_handle(match.state, take_handle(match.state));
    }

    match.worm(1, 2).block.handle_slot = 4;
    REQUIRE(registry.handle_to_slot[4] == 1u);
    send(match, 1, MessageId::TURN_STARTS, {1});
    // Message FOCUS_WORMS reached worm 2, whose turn it is not.
    CHECK(registry.handle_to_slot[4] == 0u);
    CHECK(registry.handle_to_slot[9] == 1u);
}

TEST_CASE("a turn that starts while a worm waits to spawn is not counted", "[team]") {
    TestMatch match({1});
    match.state.data.teams.worm_awaiting_spawn = 1;
    Team& team = match.team(1);
    team.unhashed.target_handle = 5;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(team.block.has_turn == 1);
    CHECK(team.block.turns_taken == 0);
    CHECK(match.state.data.alliance_turns[0] == 0);
    CHECK(team.unhashed.target_handle == 5);
}

TEST_CASE("a turn whose worm is gone stops the match before the worm hears it or the team waits", "[team]") {
    TestMatch match({1});
    match.state.settings.ready_seconds = 3;
    Team& team = match.team(1);
    team.block.worm = 2;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(team.block.has_turn == 1);
    CHECK(match.worm(1, 1).block.has_turn == 0u);
    CHECK(team.block.ready_countdown_ms == 0);
    CHECK(match.manager().turn.timer_frozen == 0u);
    // Another team's turn is not this team's.
    TestMatch other({1, 1});
    send(other, 1, MessageId::TURN_STARTS, {2});
    CHECK(other.team(1).block.has_turn == 0);
}

TEST_CASE("a computer team's turn is noted, eases its level by 15 and has no wait", "[team]") {
    for (const auto& [before, after] : {std::pair{20, 5}, std::pair{10, 0}}) {
        TestMatch match({1});
        match.state.settings.ready_seconds = 3;
        Team& team = match.team(1);
        team.block.player = -1;
        team.block.computer_level = before;
        team.transient.weapon_traits.shows_fuse = 1;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(noted(match.state, "a computer team's turn"));
        CHECK(noted(match.state, "a computer team's weapon choice"));
        CHECK(team.block.computer_level == after);
        CHECK(team.block.computer_turn == 1);
        CHECK(team.block.ready_countdown_ms == 0);
        CHECK(match.manager().turn.timer_frozen == 0u);
        // Not this machine's team: its traits stay.
        CHECK(team.transient.weapon_traits.shows_fuse == 1);
    }
}

TEST_CASE("a computer team's weapon choice is noted only from logic version -2", "[team]") {
    TestMatch match({1});
    match.state.settings.logic_version = -3;
    match.team(1).block.player = -1;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(noted(match.state, "a computer team's turn"));
    CHECK_FALSE(noted(match.state, "a computer team's weapon choice"));
}

TEST_CASE("this machine's team forgets its weapon's traits at its turn's start; another machine's keeps them",
          "[team]") {
    for (const std::int32_t player : {0, 1}) {
        TestMatch match({1});
        Team& team = match.team(1);
        team.block.player = player;
        team.transient.weapon_traits.shows_fuse = 1;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(team.transient.weapon_traits.shows_fuse == (player == 0 ? 0 : 1));
        // With no wait in the scheme the turn starts at once.
        CHECK(team.block.ready_countdown_ms == 0);
        CHECK(match.manager().turn.timer_frozen == 0u);
    }
}

TEST_CASE("from its alliance's second turn a team's delayed weapons count down; one freed in stock is announced",
          "[team]") {
    TestMatch match({1});
    match.state.data.alliance_turns[0] = 1;
    AllianceInventory& stock = inventory(match);
    stock.flags[5] = 1;
    stock.counts[5] = 3;
    stock.flags[6] = 3;
    stock.flags[7] = -1;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(stock.flags[5] == 0);
    CHECK(stock.flags[6] == 2);
    CHECK(stock.flags[7] == -1);
    // The worm's reaction to its turn and the team's announcement: a draw
    // and a line each.
    CHECK(board_lines(match.state) == 2u);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 2));
}

TEST_CASE("from logic version 413 a weapon freed with none in stock is not announced", "[team]") {
    for (const std::int32_t version : {412, 413}) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        match.state.data.alliance_turns[0] = 1;
        inventory(match).flags[6] = 1;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(inventory(match).flags[6] == 0);
        CHECK(board_lines(match.state) == (version >= 413 ? 1u : 2u));
    }

    // One in stock is announced.
    TestMatch stocked({1});
    stocked.state.settings.logic_version = 413;
    stocked.state.data.alliance_turns[0] = 1;
    inventory(stocked).flags[6] = 1;
    inventory(stocked).counts[6] = 1;
    send(stocked, 1, MessageId::TURN_STARTS, {1});
    CHECK(board_lines(stocked.state) == 2u);
}

TEST_CASE("an alliance's first turn counts no delay down; before logic version 301 the team's own turns count",
          "[team]") {
    struct Case {
        std::int32_t version;
        std::int32_t alliance_turns;
        std::int32_t team_turns;
        std::int32_t delay;
    };

    // The turn's start adds one to both counts first.
    for (const Case test : {Case{400, 0, 5, 2}, Case{400, 1, 0, 1}, Case{300, 5, 0, 2}, Case{300, 0, 1, 1}}) {
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        match.state.data.alliance_turns[0] = test.alliance_turns;
        match.team(1).block.turns_taken = test.team_turns;
        inventory(match).flags[5] = 2;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(inventory(match).flags[5] == test.delay);
    }
}

TEST_CASE("the turn's worm takes the weapon it kept, and the team hears the choice back", "[team]") {
    TestMatch match({1});
    match.state.setup.weapons[5].kept = 1;
    inventory(match).counts[5] = 1;
    match.record(1, 1).kept_weapon = 5;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(match.record(1, 1).kept_weapon == 5u);
    // Message SELECT_WEAPON went to the manager, which passed it to the team and on to
    // its worm.
    CHECK(match.team(1).block.weapon == Weapon::SHEEP_LAUNCHER);
    CHECK(match.worm(1, 1).block.weapon == 5u);
}

TEST_CASE("a kept weapon no longer kept, past the table or out of stock gives way to a fresh pick", "[team]") {
    struct Case {
        std::uint32_t kept_weapon;
        std::int32_t still_kept;
        std::int32_t stock;
    };

    for (const Case test : {Case{5, 0, 1}, Case{80, 1, 0}, Case{5, 1, 0}}) {
        TestMatch match({1});
        match.state.setup.weapons[5].kept = test.still_kept;
        inventory(match).counts[5] = test.stock;
        match.state.setup.weapons[6].kept = 1;
        inventory(match).counts[6] = 1;
        match.record(1, 1).kept_weapon = test.kept_weapon;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(match.record(1, 1).kept_weapon == 6u);
        CHECK(match.team(1).block.weapon == Weapon::GRENADE);
    }
}

TEST_CASE("a worm waiting to be placed takes the placement weapon, one more of it in stock", "[team]") {
    for (const auto& [before, after] : {std::pair{0, 1}, std::pair{-1, -1}}) {
        TestMatch match({1});
        match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
        inventory(match).counts[weapon_index(Weapon::TELEPORT)] = before;
        send(match, 1, MessageId::TURN_STARTS, {1});
        CHECK(inventory(match).counts[weapon_index(Weapon::TELEPORT)] == after);
        CHECK(match.record(1, 1).kept_weapon == 40u);
        CHECK(match.team(1).block.weapon == Weapon::TELEPORT);
    }
}

TEST_CASE("with nothing in stock the turn's worm takes no weapon", "[team]") {
    TestMatch match({1});
    match.state.setup.weapons[7].kept = 1;
    match.record(1, 1).kept_weapon = 7;
    send(match, 1, MessageId::TURN_STARTS, {1});
    CHECK(match.record(1, 1).kept_weapon == 0u);
    CHECK(match.team(1).block.weapon == Weapon::NONE);
    CHECK(match.worm(1, 1).block.weapon == 0u);
}

// The weapon kept for the next turn (through message WEAPON_PUT_AWAY).

TEST_CASE("a worm hanging on picks a kept weapon fired at once first", "[team]") {
    // States JET_PACK and NINJA_ROPE to PARACHUTE: the jet pack, the rope, the bungee and the
    // parachute.
    for (const WormState state : {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::PARACHUTE}) {
        TestMatch match({1});
        match.record(1, 1).control_state = state;
        arm(match, {{definition_with(AimStyle::NONE, 1), 1},
                    {definition_with(AimStyle::PLACED, 1), 0},
                    {definition_with(AimStyle::PLACED, 0), 1},
                    {aimed_def(1), 1},
                    {definition_with(AimStyle::PLACED, 1), 1}});
        CHECK(next_turn_weapon(match) == Weapon::SHEEP_LAUNCHER);
    }
}

TEST_CASE("a worm hanging on with no such kept weapon picks any fired at once that needs no aim", "[team]") {
    TestMatch match({1});
    match.record(1, 1).control_state = WormState::BUNGEE;
    arm(match, {{definition_with(AimStyle::NONE, 1), 1},
                {definition_with(AimStyle::PLACED, 1), 0},
                {aimed_def(0), 1},
                {definition_with(AimStyle::PLACED, 0), 1}});
    CHECK(next_turn_weapon(match) == Weapon::HOMING_PIGEON);
}

TEST_CASE("a worm in any other state skips the picks for a worm hanging on", "[team]") {
    for (const WormState state : {WormState::LANDING, WormState::FALLING}) {
        TestMatch match({1});
        match.record(1, 1).control_state = state;
        arm(match, {{definition_with(AimStyle::NONE, 1), 1},
                    {definition_with(AimStyle::PLACED, 1), 0},
                    {definition_with(AimStyle::PLACED, 0), 1},
                    {aimed_def(1), 1},
                    {definition_with(AimStyle::PLACED, 1), 1}});
        CHECK(next_turn_weapon(match) == Weapon::BAZOOKA);
    }
}

TEST_CASE("a worm hanging on with nothing fired at once picks as any other worm", "[team]") {
    TestMatch match({1});
    match.record(1, 1).control_state = WormState::JET_PACK;
    arm(match, {{definition_with(AimStyle::NONE, 1), 1}});
    CHECK(next_turn_weapon(match) == Weapon::BAZOOKA);
}

TEST_CASE("a team with flag 4 prefers its kept weapons of aim style 1 with options 2 or 4", "[team]") {
    TestMatch match({1});
    arm(match, {{definition_with(AimStyle::NONE, 1), 1},
                {definition_with(AimStyle::AIMED, 1, 0), 1},
                {definition_with(AimStyle::AIMED, 1, 2), 0},
                {definition_with(AimStyle::AIMED, 0, 4), 1},
                {definition_with(AimStyle::AIMED, 1, 4), 1}});
    CHECK(next_turn_weapon(match) == Weapon::BAZOOKA);
    match.state.data.teams.teams[0].flags = 4;
    CHECK(next_turn_weapon(match) == Weapon::SHEEP_LAUNCHER);
    // Without one in stock the team picks as any other.
    inventory(match).counts[5] = 0;
    CHECK(next_turn_weapon(match) == Weapon::BAZOOKA);
}

TEST_CASE("otherwise the worm picks the first kept weapon in stock that needs no aim, or none", "[team]") {
    TestMatch match({1});
    arm(match, {{definition_with(AimStyle::NONE, 1), 0},
                {definition_with(AimStyle::NONE, 0), 1},
                {aimed_def(1), 1},
                {directed_def(1), 1},
                {definition_with(AimStyle::NONE, 1), 1}});
    CHECK(next_turn_weapon(match) == Weapon::SHEEP_LAUNCHER);
    inventory(match).counts[5] = 0;
    CHECK(next_turn_weapon(match) == Weapon::NONE);
}

// The weapon done with (message WEAPON_PUT_AWAY).

TEST_CASE("a weapon done with leaves a dead worm nothing for its next turn", "[team]") {
    TestMatch match({1});
    match.record(1, 1).health = 0;
    match.team(1).block.reselect_weapon = Weapon::AXE;
    CHECK(next_turn_weapon(match) == Weapon::NONE);
}

TEST_CASE("a kept weapon is selected again for the next turn while the team has any", "[team]") {
    TestMatch match({1});
    match.state.setup.weapons[5].kept = 1;
    match.team(1).block.weapon = Weapon::SHEEP_LAUNCHER;
    inventory(match).counts[5] = 1;
    CHECK(next_turn_weapon(match) == Weapon::SHEEP_LAUNCHER);
    inventory(match).counts[5] = 0;
    CHECK(next_turn_weapon(match) == Weapon::NONE);
}

TEST_CASE("the ammo a used weapon owes is taken once it is done with; unlimited ammo stays so", "[team]") {
    for (const auto& [before, after] : {std::pair{2, 1}, std::pair{-1, -1}, std::pair{0, 0}}) {
        TestMatch match({1});
        Team& team = match.team(1);
        team.block.ammo_owed = 1;
        team.block.weapon = Weapon::SHEEP_LAUNCHER;
        inventory(match).counts[5] = before;
        send(match, 1, MessageId::WEAPON_PUT_AWAY, {1});
        CHECK(inventory(match).counts[5] == after);
        CHECK(team.block.ammo_owed == 0);
        CHECK(team.block.weapon == Weapon::NONE);
    }
}

TEST_CASE("a weapon done with clears the traits and, from logic version 357, sets the 0x3F0 flag", "[team]") {
    struct Case {
        std::int32_t version;
        std::int32_t before;
        std::int32_t after;
    };

    for (const Case test : {Case{357, 0, 1}, Case{356, 0, 0}, Case{400, 2, 2}}) {
        TestMatch match({1});
        Team& team = match.team(1);
        match.state.settings.logic_version = test.version;
        team.unhashed.target_handle = test.before;
        team.transient.weapon_traits.shows_fuse = 1;
        send(match, 1, MessageId::WEAPON_PUT_AWAY, {1});
        CHECK(team.unhashed.target_handle == test.after);
        CHECK(team.transient.weapon_traits == WeaponTraits{});
    }

    // Another team's weapon is not this team's.
    TestMatch match({1, 1});
    match.team(1).block.reselect_weapon = Weapon::AXE;
    send(match, 1, MessageId::WEAPON_PUT_AWAY, {2});
    CHECK(match.team(1).block.reselect_weapon == Weapon::AXE);
}

// The weapon used (message WEAPON_USED).

TEST_CASE("a weapon used owes its ammo; a single shot says nothing", "[team]") {
    TestMatch match({1, 1});
    send(match, 1, MessageId::WEAPON_USED, {2});
    CHECK(match.team(1).block.ammo_owed == 0);
    send(match, 1, MessageId::WEAPON_USED, {1});
    CHECK(match.team(1).block.ammo_owed == 1);
    CHECK(board_lines(match.state) == 0u);
}

TEST_CASE("a weapon of several shots says so, clearing the board unless several are left and the line is plural",
          "[team]") {
    struct Case {
        std::int32_t used;
        std::uint8_t plural;
        std::uint32_t lines;
    };

    // Three shots; two lines wait on the board, and a clearing line leaves
    // only itself.
    for (const Case test : {Case{2, 0, 1}, Case{1, 0, 1}, Case{1, 1, 3}, Case{2, 1, 1}}) {
        TestMatch match({1});
        match.state.setup.plural_speech = test.plural;
        post_line(match.state, 1, false);
        post_line(match.state, 1, false);
        send(match, 1, MessageId::WEAPON_USED, {1, 0, test.used, 3});
        CHECK(board_lines(match.state) == test.lines);
    }
}

TEST_CASE("a weapon used with word 6 set and word 4 above 1 takes one of it at once", "[team]") {
    struct Case {
        std::int32_t word_4;
        std::int32_t word_6;
        std::int32_t before;
        std::int32_t after;
    };

    for (const Case test :
         {Case{2, 1, 3, 2}, Case{1, 1, 3, 3}, Case{2, 0, 3, 3}, Case{2, 1, -1, -1}, Case{2, 1, 0, 0}}) {
        TestMatch match({1});
        match.team(1).block.weapon = Weapon::SHEEP_LAUNCHER;
        inventory(match).counts[5] = test.before;
        send(match, 1, MessageId::WEAPON_USED, {1, 0, 0, 0, test.word_4, 0, test.word_6});
        CHECK(inventory(match).counts[5] == test.after);
    }
}

// The turn's worm done (WORM_DONE) and back (WORM_FREE).

TEST_CASE("the team's worm is done with message WORM_DONE and back with WORM_FREE, and its worm hears each", "[team]") {
    TestMatch match = turn_of_team_1({2});
    const Team& team = match.team(1);
    send(match, 1, MessageId::WORM_DONE, {2});
    CHECK(team.block.worm_done == 0);
    send(match, 1, MessageId::WORM_DONE, {1});
    CHECK(team.block.worm_done == 1);
    CHECK(match.worm(1, 1).block.turn_ending == 1u);
    CHECK(match.worm(1, 2).block.turn_ending == 0u);
    send(match, 1, MessageId::WORM_FREE, {2});
    CHECK(team.block.worm_done == 1);
    send(match, 1, MessageId::WORM_FREE, {1});
    CHECK(team.block.worm_done == 0);
    CHECK(match.worm(1, 1).block.turn_ending == 0u);
}

// The turn's end (message TURN_ENDS).

TEST_CASE("a team's turn ends: its worm hears it, its hands are emptied and the physics runs 100 frames", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Team& team = match.team(1);
    Worm& worm = match.worm(1, 1);
    worm.block.has_turn = 1;
    set_active_worm(match.state, 1, 1);
    TeamBlock& block = team.block;
    block.worm_done = 1;
    block.weapon = Weapon::SHEEP_LAUNCHER;
    block.reselect_weapon = Weapon::GRENADE;
    block.reselect_blocked = 1;
    block.ready_countdown_ms = 500;
    team.unhashed.marked = 1;
    match.manager().turn.timer_frozen = 1;
    send(match, 1, MessageId::TURN_ENDS, {1});
    CHECK(worm.block.has_turn == 0u);
    CHECK(block.has_turn == 0);
    CHECK(block.worm_done == 0);
    CHECK(block.weapon == Weapon::NONE);
    CHECK(block.reselect_weapon == Weapon::NONE);
    CHECK(block.reselect_blocked == 0);
    CHECK(team.unhashed.marked == 0);
    CHECK(match.state.data.teams.teams[0].active_worm == 0u);
    CHECK(match.state.transient.active_teams.count == 0);
    // The wait is over: message TEAM_READY.
    CHECK(block.ready_countdown_ms == 0);
    CHECK(match.manager().turn.timer_frozen == 0u);
    CHECK(match.state.data.frame.physics_countdown == 100);
    CHECK(match.state.transient.lose_control_timer == 100);
    CHECK_FALSE(noted(match.state, "a computer team's end of turn"));
}

TEST_CASE("a turn's end does not reach a worm that is gone, and a busy team keeps its pending effect", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Team& team = match.team(1);
    match.worm(1, 1).block.has_turn = 1;
    match.record(1, 1).control_state = WormState::DEAD;
    team.block.busy = 1;
    team.unhashed.marked = 1;
    send(match, 1, MessageId::TURN_ENDS, {1});
    CHECK(match.worm(1, 1).block.has_turn == 1u);
    CHECK(team.block.has_turn == 0);
    CHECK(team.unhashed.marked == 1);
}

TEST_CASE("the ammo the turn's weapon owes is taken at the turn's end", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Team& team = match.team(1);
    team.block.ammo_owed = 1;
    team.block.weapon = Weapon::SHEEP_LAUNCHER;
    inventory(match).counts[5] = 2;
    send(match, 1, MessageId::TURN_ENDS, {1});
    CHECK(inventory(match).counts[5] == 1);
    CHECK(team.block.ammo_owed == 0);
}

TEST_CASE("from logic version 24 a worm waiting to be placed shortens the turn's end to 12 frames", "[team]") {
    for (const auto& [version, frames] : {std::pair{24, 12}, std::pair{23, 100}}) {
        TestMatch match = turn_of_team_1({1});
        match.state.settings.logic_version = version;
        match.record(1, 1).control_state = WormState::AWAITING_SPAWN;
        send(match, 1, MessageId::TURN_ENDS, {1});
        CHECK(match.state.data.frame.physics_countdown == frames);
    }
}

TEST_CASE("from logic version 455 a worm in state IDLE_BLOCKED of a team in play holds the turn's end 36 frames",
          "[team]") {
    struct Case {
        std::int32_t version;
        bool out;
        std::uint32_t team_count;
        std::int32_t frames;
    };

    // Team 3 has no worms and is passed over; past six teams the records
    // end.
    for (const Case test :
         {Case{455, false, 3, 36}, Case{454, false, 3, 100}, Case{455, true, 3, 100}, Case{455, false, 7, 36}}) {
        TestMatch match = turn_of_team_1({1, 1, 0});
        match.state.settings.logic_version = test.version;
        match.state.data.teams.team_count = test.team_count;
        match.record(2, 1).control_state = WormState::IDLE_BLOCKED;
        match.state.data.teams.teams[1].eliminated = test.out ? 1u : 0u;
        send(match, 1, MessageId::TURN_ENDS, {1});
        CHECK(match.state.data.frame.physics_countdown == test.frames);
    }

    // No worm in that state: 100 frames.
    TestMatch match = turn_of_team_1({1, 1});
    match.state.settings.logic_version = 455;
    send(match, 1, MessageId::TURN_ENDS, {1});
    CHECK(match.state.data.frame.physics_countdown == 100);
}

TEST_CASE("a computer team's turn end raises its level by 40, to at most 100, and is noted", "[team]") {
    struct Case {
        std::int32_t computer_flag;
        std::int32_t before;
        std::int32_t after;
    };

    for (const Case test : {Case{1, 30, 70}, Case{1, 70, 100}, Case{0, 30, 30}}) {
        TestMatch match = turn_of_team_1({1});
        Team& team = match.team(1);
        team.block.player = -1;
        team.block.computer_turn = test.computer_flag;
        team.block.computer_level = test.before;
        send(match, 1, MessageId::TURN_ENDS, {1});
        CHECK(team.block.computer_level == test.after);
        CHECK(noted(match.state, "a computer team's end of turn"));
    }

    // Another team's turn end is not this team's.
    TestMatch match = turn_of_team_1({1, 1});
    send(match, 1, MessageId::TURN_ENDS, {2});
    CHECK(match.team(1).block.has_turn == 1);
}

// The reselect's block (RETREAT_STARTS, RETREAT_ENDS) and the worm switch (SWITCH_WORM).

TEST_CASE("60 blocks and 61 frees the team's reselect, and both reach its worms whichever team they name", "[team]") {
    TestMatch match({1, 1});
    const Team& team = match.team(1);
    const Worm& worm = match.worm(1, 1);
    send(match, 1, MessageId::RETREAT_STARTS, {1});
    CHECK(team.block.reselect_blocked == 1);
    CHECK(worm.block.charge_suspended == 1u);
    send(match, 1, MessageId::RETREAT_ENDS, {1});
    CHECK(team.block.reselect_blocked == 0);
    CHECK(worm.block.charge_suspended == 0u);
    send(match, 1, MessageId::RETREAT_STARTS, {2});
    CHECK(team.block.reselect_blocked == 0);
    CHECK(worm.block.charge_suspended == 1u);
}

TEST_CASE("outside its turn the team takes the worm named, dropping its traits and pending effect", "[team]") {
    TestMatch match({2});
    Team& team = match.team(1);
    team.transient.weapon_traits.shows_fuse = 1;
    team.unhashed.marked = 1;
    send(match, 1, MessageId::SWITCH_WORM, {1, 2});
    CHECK(team.block.worm == 2);
    CHECK(team.transient.weapon_traits == WeaponTraits{});
    CHECK(team.unhashed.marked == 0);
    CHECK(match.worm(1, 2).block.has_turn == 0u);
    // Another team's switch is not this team's.
    send(match, 1, MessageId::SWITCH_WORM, {2, 1});
    CHECK(team.block.worm == 2);
}

TEST_CASE("a switch to a worm past the eight is left unported", "[team]") {
    TestMatch match({2});
    Team& team = match.team(1);
    const std::int32_t before = team.block.worm;

    for (const std::int32_t worm : {0, 9, -1}) {
        send(match, 1, MessageId::SWITCH_WORM, {1, worm});
        CAPTURE(worm);
        CHECK(team.block.worm == before);
    }

    CHECK(noted(match.state, "command 63 for a worm past the eight"));
}

TEST_CASE("naming the worm in play during the turn hands nothing over", "[team]") {
    TestMatch match = turn_of_team_1({2});
    match.worm(1, 1).block.has_turn = 1;
    send(match, 1, MessageId::SWITCH_WORM, {1, 1});
    CHECK(match.team(1).block.worm == 1);
    CHECK(match.worm(1, 1).block.has_turn == 1u);
}

TEST_CASE("in the turn the worm leaving hears its turn end, the worm coming its turn start, and takes its weapon",
          "[team]") {
    for (const std::int32_t version : {486, 487}) {
        TestMatch match = turn_of_team_1({2});
        match.state.settings.logic_version = version;
        Team& team = match.team(1);
        team.block.reselect_weapon = Weapon::AXE;
        match.worm(1, 1).block.has_turn = 1;
        set_active_worm(match.state, 1, 1);
        match.state.setup.weapons[5].kept = 1;
        inventory(match).counts[5] = 1;
        match.record(1, 2).kept_weapon = 5;
        send(match, 1, MessageId::SWITCH_WORM, {1, 2});
        CHECK(match.worm(1, 1).block.has_turn == 0u);
        CHECK(match.worm(1, 2).block.has_turn == 1u);
        CHECK(match.state.data.teams.teams[0].active_worm == 2u);
        CHECK(team.block.worm == 2);
        CHECK(team.block.weapon == Weapon::SHEEP_LAUNCHER);
        // From logic version 487 the weapon asked for is forgotten.
        CHECK(team.block.reselect_weapon == (version >= 487 ? Weapon::NONE : Weapon::AXE));
    }
}

// The next worm (message NEXT_WORM).

TEST_CASE("the team's next worm is the next one standing in roster order, round to the first", "[team]") {
    TestMatch match({3});
    Team& team = match.team(1);
    team.block.worm = 2;
    match.record(1, 3).health = 0;
    send(match, 1, MessageId::NEXT_WORM, {1});
    CHECK(team.block.worm == 1);
    // Another team's message chooses nothing.
    send(match, 1, MessageId::NEXT_WORM, {2});
    CHECK(team.block.worm == 1);
}

TEST_CASE("with no worm standing the match stops, before logic version 491", "[team]") {
    for (const std::int32_t version : {490, 491}) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.record(1, 1).health = 0;
        match.record(1, 2).health = 0;
        send(match, 1, MessageId::NEXT_WORM, {1});
        CHECK(match.team(1).block.worm == 1);
        CHECK(match.state.data.random.game_state == (version < 491 ? GameState::FAULT : GameState::PLAYING));
    }
}

TEST_CASE("choosing the next worm ends the team's wait unless the scheme keeps it", "[team]") {
    for (const bool keeps : {false, true}) {
        TestMatch match({2});
        match.state.settings.worm_choice_keeps_wait = keeps;
        Team& team = match.team(1);
        team.block.ready_countdown_ms = 1000;
        match.manager().turn.timer_frozen = 1;
        send(match, 1, MessageId::NEXT_WORM, {1});
        CHECK(team.block.worm == 2);
        CHECK(team.block.ready_countdown_ms == (keeps ? 1000 : 0));
        CHECK(match.manager().turn.timer_frozen == (keeps ? 1u : 0u));
    }
}

TEST_CASE("from logic version 487 a team whose worm is done chooses no other", "[team]") {
    for (const std::int32_t version : {486, 487}) {
        TestMatch match({2});
        match.state.settings.logic_version = version;
        match.team(1).block.worm_done = 1;
        send(match, 1, MessageId::NEXT_WORM, {1});
        CHECK(match.team(1).block.worm == (version >= 487 ? 1 : 2));
    }
}

TEST_CASE("in the random worm order the next worm comes out of the team's bag, which refills once empty", "[team]") {
    TestMatch match = random_order({2}, {2});
    const TeamBlock& block = match.team(1).block;
    send(match, 1, MessageId::NEXT_WORM, {1});
    CHECK(block.worm == 2);
    // The bag gave up its only worm and took the drawn one back.
    CHECK(block.worm_bag_count == 1);
    CHECK(block.worm_bag[0] == 2);
    CHECK(block.used_worm_bag_count == 0);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("a worm drawn from the bag waits in the used bag", "[team]") {
    // The first draw from a zero generator on frame 0, 0x3C6EF35F, is odd in
    // its low half: of two worms it takes the second.
    TestMatch match = random_order({2}, {1, 2});
    const TeamBlock& block = match.team(1).block;
    send(match, 1, MessageId::NEXT_WORM, {1});
    CHECK(block.worm == 2);
    CHECK(block.worm_bag_count == 1);
    CHECK(block.worm_bag[0] == 1);
    CHECK(block.used_worm_bag_count == 1);
    CHECK(block.used_worm_bag[0] == 2);
}

TEST_CASE("a worm past the team's count is drawn again, unless the order is loose", "[team]") {
    TestMatch strict = random_order({2}, {2, 3});
    send(strict, 1, MessageId::NEXT_WORM, {1});
    const TeamBlock& block = strict.team(1).block;
    CHECK(block.worm == 2);
    // Both drawn, the bag took them back in the order they were drawn.
    CHECK(block.worm_bag_count == 2);
    CHECK(block.worm_bag[0] == 3);
    CHECK(block.worm_bag[1] == 2);
    CHECK(block.used_worm_bag_count == 0);
    CHECK(strict.state.data.random.match_random == after_draws(0, 0, 2));

    TestMatch loose = random_order({2}, {2, 3});
    loose.state.setup.loose_worm_order = 1;
    loose.record(1, 3).health = 50;
    send(loose, 1, MessageId::NEXT_WORM, {1});
    CHECK(loose.team(1).block.worm == 3);
    CHECK(loose.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("a draw of the team's current worm is retried twice while the turn's worm may be chosen", "[team]") {
    TestMatch match = random_order({2}, {1});
    match.state.data.frame.worm_select = 1;
    send(match, 1, MessageId::NEXT_WORM, {1});
    // The third try keeps it.
    CHECK(match.team(1).block.worm == 1);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 3));

    TestMatch once = random_order({2}, {1});
    send(once, 1, MessageId::NEXT_WORM, {1});
    CHECK(once.team(1).block.worm == 1);
    CHECK(once.state.data.random.match_random == after_draws(0, 0, 1));
}

TEST_CASE("a bag of fallen worms is given up after twice the team's count of draws", "[team]") {
    TestMatch match = random_order({2}, {2});
    match.record(1, 2).health = 0;
    send(match, 1, MessageId::NEXT_WORM, {1});
    CHECK(match.team(1).block.worm == 1);
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(match.state.data.random.match_random == after_draws(0, 0, 4));
}

TEST_CASE("a bag entry outside the eight worm slots never stands", "[team]") {
    for (const std::int32_t entry : {0, 9}) {
        TestMatch match = random_order({2}, {entry});
        match.state.setup.loose_worm_order = 1;
        send(match, 1, MessageId::NEXT_WORM, {1});
        CHECK(match.team(1).block.worm == 1);
        CHECK(match.state.data.random.game_state == GameState::FAULT);
    }
}

TEST_CASE("a team with no worms in the random order stops the match without a draw", "[team]") {
    TestMatch match = random_order({2}, {1});
    match.state.data.teams.teams[0].worm_count = 0;
    send(match, 1, MessageId::NEXT_WORM, {1});
    CHECK(match.state.data.random.game_state == GameState::FAULT);
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("an empty worm bag is noted where WA.exe faults; the match stops before logic version 491", "[team]") {
    for (const std::int32_t version : {490, 491}) {
        TestMatch match = random_order({2}, {});
        match.state.settings.logic_version = version;
        send(match, 1, MessageId::NEXT_WORM, {1});
        CHECK(noted(match.state, "a division WA.exe faults on (an empty worm bag)"));
        CHECK(match.team(1).block.worm == 1);
        CHECK(match.state.data.random.game_state == (version < 491 ? GameState::FAULT : GameState::PLAYING));
    }
}

// The rest of the team's messages.

TEST_CASE("69 opens the weapon choice and 70 closes it, whichever team they name, and the worms hear both", "[team]") {
    TestMatch match({1});
    const Team& team = match.team(1);
    const Worm& worm = match.worm(1, 1);
    send(match, 1, MessageId::ACTIVATE, {2});
    CHECK(team.block.weapon_choice_open == 1);
    CHECK(worm.block.active == 1u);
    send(match, 1, MessageId::CLOSE_WEAPON_CHOICE, {2});
    CHECK(team.block.weapon_choice_open == 0);
    CHECK(worm.block.active == 0u);
}

TEST_CASE("message KEY_PRESSED for the team ends its wait and goes on to its worms", "[team]") {
    TestMatch match({1, 1});
    Team& team = match.team(1);
    team.block.ready_countdown_ms = 2000;
    match.manager().turn.timer_frozen = 1;
    send(match, 1, MessageId::KEY_PRESSED, {2, 1});
    CHECK(team.block.ready_countdown_ms == 2000);
    CHECK(match.worm(1, 1).block.pickup_scan_pending == 0u);
    send(match, 1, MessageId::KEY_PRESSED, {1, 1});
    CHECK(team.block.ready_countdown_ms == 0);
    CHECK(match.manager().turn.timer_frozen == 0u);
    // The worm it names scans for crates again.
    CHECK(match.worm(1, 1).block.pickup_scan_pending == 1u);
    // With no wait running the manager hears nothing.
    match.manager().turn.timer_frozen = 1;
    send(match, 1, MessageId::KEY_PRESSED, {1, 1});
    CHECK(match.manager().turn.timer_frozen == 1u);
}

TEST_CASE("the team counts its weapon's effects up (76) and down (78); the last one clears the pending effect",
          "[team]") {
    TestMatch match({1});
    Team& team = match.team(1);
    send(match, 1, MessageId::PROJECTILE_LAUNCHED);
    send(match, 1, MessageId::PROJECTILE_LAUNCHED);
    CHECK(team.block.busy == 2);
    team.unhashed.marked = 1;
    send(match, 1, MessageId::PROJECTILE_GONE);
    CHECK(team.block.busy == 1);
    CHECK(team.unhashed.marked == 1);
    send(match, 1, MessageId::PROJECTILE_GONE);
    CHECK(team.block.busy == 0);
    CHECK(team.unhashed.marked == 0);
}

TEST_CASE("a crate's ping sounds once for the team until its next weapon choice", "[team]") {
    TestMatch match({1, 1});
    const Team& team = match.team(1);
    send(match, 1, MessageId::CRATE_PINGED, {2});
    CHECK(team.block.crate_pinged == 0);
    send(match, 1, MessageId::CRATE_PINGED, {1});
    CHECK(team.block.crate_pinged == 1);
    send(match, 1, MessageId::CRATE_PINGED, {1});
    CHECK(team.block.crate_pinged == 1);
}

TEST_CASE("the team's own 79 and 80, 82 and 83, 123 and 124 count up and down", "[team]") {
    TestMatch match({1, 1});
    const Team& team = match.team(1);

    for (const MessageId id :
         {MessageId::FLIGHT_STARTED, MessageId::FLIGHT_STARTED, MessageId::FLIGHT_ENDED, MessageId::DETONATOR_ARMED,
          MessageId::DETONATOR_ARMED, MessageId::DETONATOR_ARMED, MessageId::DETONATOR_GONE, MessageId::SHOT_STOPPED,
          MessageId::SHOT_STOPPED, MessageId::STOPPED_SHOT_GONE}) {
        send(match, 1, id, {1});
    }

    CHECK(team.block.walking_shots == 1);
    CHECK(team.block.detonators_out == 2);
    CHECK(team.transient.stopped_shots == 1);

    for (const MessageId id : {MessageId::FLIGHT_STARTED, MessageId::FLIGHT_ENDED, MessageId::DETONATOR_ARMED,
                               MessageId::DETONATOR_GONE, MessageId::SHOT_STOPPED, MessageId::STOPPED_SHOT_GONE}) {
        send(match, 1, id, {2});
        CHECK(team.block.walking_shots == 1);
        CHECK(team.block.detonators_out == 2);
        CHECK(team.transient.stopped_shots == 1);
    }
}

TEST_CASE("message INPUT_SCAN aims with the weapon in hand", "[team]") {
    TestMatch match({1});
    match.team(1).block.weapon = Weapon::CLUSTER_BOMB;
    send(match, 1, MessageId::INPUT_SCAN, {2});
    CHECK(match.team(1).transient.aim_weapon == Weapon::CLUSTER_BOMB);
}

TEST_CASE("in the turn message ROUND_END_BEGINS has the worm give its owed placement weapon back", "[team]") {
    TestMatch match = turn_of_team_1({1});
    Worm& worm = match.worm(1, 1);
    worm.block.placement_owed = 1;
    inventory(match).counts[weapon_index(Weapon::TELEPORT)] = 2;
    match.team(1).block.has_turn = 0;
    send(match, 1, MessageId::ROUND_END_BEGINS);
    CHECK(worm.block.placement_owed == 1);
    match.team(1).block.has_turn = 1;
    send(match, 1, MessageId::ROUND_END_BEGINS);
    CHECK(worm.block.placement_owed == 0);
    CHECK(inventory(match).counts[weapon_index(Weapon::TELEPORT)] == 1);
}

TEST_CASE("message TIMEOUT empties the team's hands and, from logic version 487, takes the ammo owed", "[team]") {
    TestMatch match({1});
    match.state.settings.logic_version = 487;
    Team& team = match.team(1);
    team.block.ammo_owed = 1;
    team.block.weapon = Weapon::SHEEP_LAUNCHER;
    team.block.reselect_weapon = Weapon::GRENADE;
    team.transient.weapon_traits.shows_fuse = 1;
    team.unhashed.marked = 1;
    inventory(match).counts[5] = 3;
    match.state.data.frame.worm_select = 1;
    send(match, 1, MessageId::TIMEOUT);
    CHECK(inventory(match).counts[5] == 2);
    CHECK(team.block.ammo_owed == 0);
    CHECK(team.block.weapon == Weapon::NONE);
    CHECK(team.block.reselect_weapon == Weapon::NONE);
    CHECK(team.transient.weapon_traits == WeaponTraits{});
    CHECK(team.unhashed.marked == 0);
    // The turn's worm can no longer be chosen.
    CHECK(match.state.data.frame.worm_select == 0u);
    // With nothing owed nothing is taken.
    team.block.weapon = Weapon::SHEEP_LAUNCHER;
    send(match, 1, MessageId::TIMEOUT);
    CHECK(inventory(match).counts[5] == 2);
}

TEST_CASE(
    "before logic version 487 message TIMEOUT leaves the ammo owed; a remembered effect and the worm choice may stay",
    "[team]") {
    TestMatch match({1});
    match.state.settings.logic_version = 486;
    match.state.settings.worm_select_after_moving = true;
    Team& team = match.team(1);
    team.block.ammo_owed = 1;
    team.block.weapon = Weapon::SHEEP_LAUNCHER;
    team.unhashed.mark_kept = 1;
    team.unhashed.marked = 1;
    inventory(match).counts[5] = 3;
    match.state.data.frame.worm_select = 1;
    send(match, 1, MessageId::TIMEOUT);
    CHECK(inventory(match).counts[5] == 3);
    CHECK(team.block.ammo_owed == 1);
    CHECK(team.block.weapon == Weapon::NONE);
    CHECK(team.unhashed.marked == 1);
    CHECK(match.state.data.frame.worm_select == 1u);
}

TEST_CASE("a placement's probe reaches the turn's worm of an old participant aiming the Teleport", "[team]") {
    TestMatch match = turn_of_team_1({2});
    match.team(1).transient.aim_weapon = Weapon::TELEPORT;
    match.state.setup.participant_below_build_583[0] = 1;
    Worm& worm = match.worm(1, 1);
    worm.block.has_turn = 1;
    worm.entity.block.resting = 3;
    send(match, 1, MessageId::TARGET_SCAN, {1, 1, (200 << 16) | 300});
    // The probe moved the worm there and back.
    CHECK(worm.entity.block.resting == 0);
}

TEST_CASE(
    "no placement probe for another team or worm, outside the turn, once done, otherwise aimed, or another player",
    "[team]") {
    struct Case {
        std::int32_t team_word;
        std::int32_t worm_word;
        std::int32_t has_turn;
        std::int32_t worm_done;
        Weapon aim_weapon;
        std::int32_t player;
    };

    for (const Case test : {Case{2, 1, 1, 0, Weapon::TELEPORT, 0}, Case{1, 2, 1, 0, Weapon::TELEPORT, 0},
                            Case{1, 1, 0, 0, Weapon::TELEPORT, 0}, Case{1, 1, 1, 1, Weapon::TELEPORT, 0},
                            Case{1, 1, 1, 0, Weapon::SHEEP_LAUNCHER, 0}, Case{1, 1, 1, 0, Weapon::TELEPORT, -1},
                            Case{1, 1, 1, 0, Weapon::TELEPORT, 1}, Case{1, 1, 1, 0, Weapon::TELEPORT, 13}}) {
        CAPTURE(test.team_word, test.worm_word, test.has_turn, test.worm_done, std::to_underlying(test.aim_weapon),
                test.player);
        TestMatch match({2, 1});
        match.state.setup.participant_below_build_583[0] = 1;
        Team& team = match.team(1);
        team.block.has_turn = test.has_turn;
        team.block.worm_done = test.worm_done;
        team.block.player = test.player;
        team.transient.aim_weapon = test.aim_weapon;
        Worm& worm = match.worm(1, 1);
        worm.block.has_turn = 1;
        worm.entity.block.resting = 3;
        send(match, 1, MessageId::TARGET_SCAN, {test.team_word, test.worm_word, (200 << 16) | 300});
        CHECK(worm.entity.block.resting == 3);
    }
}
