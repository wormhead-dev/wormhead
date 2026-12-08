// SPDX-License-Identifier: GPL-3.0-or-later
#include <manager/lines.hh>
#include <weapons/traits.hh>
#include <worms/worm.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/messages/status_line.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::time_sprites;

namespace {

// A message to a worm, its first payload words given.
void send(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}, std::uint32_t team = 1,
          std::uint32_t slot = 1) {
    const Payload payload = payload_of(words);
    match.deliver(match.worm_id(team, slot), Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
}

void destroy(TestMatch& match, std::uint32_t team, std::uint32_t slot) {
    Worm& worm = match.worm(team, slot);
    match.call(match.worm_id(team, slot), [&](auto&, MatchDelivery& delivery) { destroy_worm(worm, delivery); });
}

// What a worm passes on goes to what it owns. A stand-in worm it owns, on
// the record of its team's second worm, shows what reached it.
Worm& add_owned_worm(TestMatch& match) {
    Worm owned{};
    owned.block.team = 1;
    owned.block.slot = 2;
    owned.block.handle_slot = -1;
    owned.entity.block.state = std::to_underlying(WormState::IDLE);
    owned.entity.block.layer = Layer::STANDING_WORMS;
    const ObjectId id = match.state.objects.add(match.worm_id(1, 1), owned);
    return match.state.objects.get<Worm>(id);
}

// Two entity handles in use: slot 5 the newest, the worm's slot 7 one older.
void hold_handles(TestMatch& match) {
    HandleRegistry& registry = match.state.data.handles;
    registry.next_handle = 2;
    registry.slot_to_handle[0] = 5;
    registry.slot_to_handle[1] = 7;
    registry.handle_to_slot[5] = 0;
    registry.handle_to_slot[7] = 1;
    match.worm(1, 1).block.handle_slot = 7;
}

// The worm's handle became the newest: the camera turns to it.
bool camera_on_worm(const TestMatch& match) {
    const HandleRegistry& registry = match.state.data.handles;
    return registry.handle_to_slot[7] == 0 && registry.handle_to_slot[5] == 1;
}

std::uint32_t after_draws(int draws) {
    wh::math::MatchRandom random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(0);
    }

    return random.state();
}

std::string damage_figure(const WormBlock& block) {
    std::string figure;

    for (std::size_t index = 9; index < block.health_text.size() && block.health_text[index] != 0; ++index) {
        figure.push_back(static_cast<char>(block.health_text[index]));
    }

    return figure;
}

}  // namespace

TEST_CASE("a message the turn does not handle is left to the worm's other cases", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    const Payload payload{};
    const auto handled = [&](MessageId id) {
        bool result = false;
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
            result = receive_turn_message(worm, Message{.id = id, .payload = payload}, delivery);
        });
        return result;
    };
    CHECK_FALSE(handled(MessageId{200}));
    CHECK(handled(MessageId::ACTIVATE));
    CHECK(worm.block.active == 1u);
}

TEST_CASE("message TURN_STARTS starts the worm's turn", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    hold_handles(match);
    worm.entity.block.state = std::to_underlying(WormState::IDLE_BLOCKED);
    block.shots = 3;
    block.shot_limit = 4;
    block.turn_counted = 1;
    block.idle_ticks = 9;
    block.target_direction = 5;
    match.state.data.frame.turn_time_ms = 4000;
    // Five lines already wait on the board.
    match.state.transient.lines.head = 5;
    send(match, MessageId::TURN_STARTS);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(block.has_turn == 1u);
    CHECK(block.active == 1u);
    CHECK(block.shots == 0);
    CHECK(block.shot_limit == 0);
    CHECK(block.turn_counted == 0u);
    CHECK(block.idle_ticks == 0);
    CHECK(block.turn_start_ms == 4000u);
    CHECK(block.target_direction == 0);
    CHECK(camera_on_worm(match));
    CHECK(match.state.data.teams.teams[0].active_worm == 1u);
    CHECK(match.state.transient.active_teams.count == 1);
    // Its reaction: a draw, and a line that clears the board first.
    CHECK(match.state.data.random.match_random == after_draws(1));
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("a worm starting its turn with a weapon shows the weapon's status line", "[worm turn]") {
    TestMatch match({1});
    match.worm(1, 1).block.weapon = 5;
    match.state.transient.lines.head = 5;
    send(match, MessageId::TURN_STARTS);
    // The status line clears the board first, the reaction with it.
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.state.transient.lines.tail == 0u);
}

TEST_CASE("a weapon status without a weapon in hand shows no settings", "[worm turn]") {
    TestMatch match({1});
    match.worm(1, 1).block.weapon = 0;
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { post_weapon_status(match.worm(1, 1), delivery); });
    const auto lines = match.events.told<LineQueued>();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text.kind == LineTextKind::WEAPON_STATUS);
    CHECK(lines[0].text.shown == 0);
}

TEST_CASE("a weapon status's fuse is its byte plus one, wrapped to a byte", "[worm turn]") {
    TestMatch match({1});
    match.worm(1, 1).block.weapon = 5;
    // files-file-937 at tick 53885: WA.exe shows "0 Sec".
    match.worm(1, 1).block.fuse_setting = 255;
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { post_weapon_status(match.worm(1, 1), delivery); });
    const auto lines = match.events.told<LineQueued>();
    REQUIRE(lines.size() == 1);
    CHECK(lines[0].text.fuse_seconds == 0);
}

TEST_CASE("a worm's turn opens with its reaction and its weapon's status, as words for the board", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = 5;
    block.weapon_ammo = 2;
    block.fuse_setting = 2;
    block.bounce_setting = Bounce::HIGH;
    block.count_setting = 4;
    // A charged, fused weapon shows its fuse and its bounce.
    WeaponDef& weapon = match.state.setup.weapons[5];
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = 3;
    send(match, MessageId::TURN_STARTS);
    const auto lines = match.events.told<LineQueued>();
    REQUIRE(lines.size() == 2);
    CHECK(lines[0].text.kind == LineTextKind::LIST);
    CHECK(lines[0].text.id == TURN_START_LIST);
    CHECK(lines[0].text.name == line_name(block.name_text));
    const WeaponTraits traits = weapon_traits(weapon);
    const LineText status = lines[1].text;
    CHECK(status.kind == LineTextKind::WEAPON_STATUS);
    CHECK(status.id == 5);
    CHECK(status.number == 2);
    CHECK(status.fuse_seconds == 3);
    CHECK(status.bounce == Bounce::HIGH);
    CHECK(status.parameter == 4);
    CHECK(status.shown == ((traits.shows_fuse != 0 ? SHOWS_FUSE : 0) | (traits.shows_bounce != 0 ? SHOWS_BOUNCE : 0) |
                           (traits.aims_at_target != 0 ? SHOWS_PARAMETER : 0)));
    CHECK(lines[1].line.team == 1);
    CHECK(lines[1].line.team_only == 1);
}

TEST_CASE("a worm starting its turn before logic version 259 aims at the map's middle", "[worm turn]") {
    TestMatch match({1});
    match.state.settings.logic_version = 258;
    match.state.setup.map_width = 1920;
    match.state.setup.map_height = 696;
    match.worm(1, 1).block.target_direction = 5;
    send(match, MessageId::TURN_STARTS);
    CHECK(match.state.unported.parts.empty());
    const WormBlock& block = match.worm(1, 1).block;
    CHECK(block.target_x == 960 * 0x10000);
    CHECK(block.target_y == 348 * 0x10000);
    CHECK(block.target_direction == -1);
    CHECK(block.target_handle == 1);
    // Before logic version -1 neither happens.
    TestMatch oldest({1});
    oldest.state.settings.logic_version = -2;
    oldest.worm(1, 1).block.target_direction = 5;
    send(oldest, MessageId::TURN_STARTS);
    CHECK(oldest.state.unported.parts.empty());
    CHECK(oldest.worm(1, 1).block.target_direction == 5);
}

TEST_CASE("message WORM_DONE ends the turn's time and a worm holding on lets go", "[worm turn]") {
    struct LetGo {
        std::uint8_t rules;
        std::int32_t version;
        std::int32_t health;
        WormState state;
        bool moving;
        WormState expected;
    };

    const std::array cases{
        LetGo{0, 400, 100, WormState::IDLE, false, WormState::IDLE},
        // Before logic version 487 the worm falls, moving or not.
        LetGo{0, 400, 100, WormState::JET_PACK, false, WormState::FALLING},
        LetGo{0, 487, 100, WormState::NINJA_ROPE, false, WormState::IDLE},
        LetGo{0, 487, 100, WormState::BUNGEE, true, WormState::FALLING},
        LetGo{0, 487, 100, WormState::PARACHUTE, false, WormState::IDLE},
        // Under control rules it holds on, until it has no health left.
        LetGo{1, 400, 0, WormState::NINJA_ROPE, false, WormState::NINJA_ROPE},
        LetGo{1, 487, 100, WormState::NINJA_ROPE, false, WormState::NINJA_ROPE},
        LetGo{1, 487, 0, WormState::NINJA_ROPE, false, WormState::IDLE},
    };

    for (const LetGo& entry : cases) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = match.worm(1, 1);
        match.state.setup.control_rules = entry.rules;
        match.state.settings.logic_version = entry.version;
        match.record(1, 1).health = entry.health;
        worm.entity.block.state = std::to_underlying(entry.state);

        if (entry.moving) {
            worm.entity.block.speed_y = Fixed::from_int(1);
        }

        send(match, MessageId::WORM_DONE);
        CAPTURE(entry.rules, entry.version, entry.health, entry.state, entry.moving);
        CHECK(worm.block.turn_ending == 1u);
        CHECK(state_of(worm) == entry.expected);
    }
}

TEST_CASE("message WORM_FREE hands the turn back to the worm", "[worm turn]") {
    TestMatch match({1});
    hold_handles(match);
    match.worm(1, 1).block.turn_ending = 1;
    send(match, MessageId::WORM_FREE);
    CHECK(match.worm(1, 1).block.turn_ending == 0u);
    CHECK(camera_on_worm(match));
}

TEST_CASE("message TURN_ENDS ends the worm's turn and counts its seconds", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    match.state.data.frame.turn_time_ms = 1000;
    send(match, MessageId::TURN_STARTS);
    block.turn_ending = 1;
    block.position_lock_state = PositionLock::ARMED;
    block.rope_used = 3;
    block.rope_flying = 4;
    match.record(1, 1).turn_seconds = 10;
    match.state.data.frame.turn_time_ms = 5500;
    send(match, MessageId::TURN_ENDS);
    CHECK(block.shots == -1);
    CHECK(block.shot_limit == -1);
    CHECK(block.active == 0u);
    CHECK(block.turn_ending == 0u);
    CHECK(block.has_turn == 0u);
    CHECK(block.position_lock_state == PositionLock::HOLDING);
    CHECK(block.position_lock_x == worm.entity.block.x.raw());
    CHECK(block.position_lock_y == worm.entity.block.y.raw());
    CHECK(block.rope_used == 0);
    CHECK(block.rope_flying == 0);
    CHECK(block.turn_end_ms == 5500u);
    // 4.5 seconds played count as 5.
    CHECK(match.record(1, 1).turn_seconds == 15);
    CHECK(match.state.data.teams.teams[0].active_worm == 0u);
    CHECK(match.state.transient.active_teams.count == 0);
}

TEST_CASE("a worm ending its turn with its weapon out stands and puts the weapon away", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.setup.weapons[5].starts_retreat = 1;
    worm.entity.block.state = std::to_underlying(WormState::CHARGING);
    worm.block.weapon = 5;
    worm.block.shots = 1;
    worm.block.shot_limit = 2;
    send(match, MessageId::TURN_ENDS);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.shots == -1);
    CHECK(worm.block.shot_limit == -1);
    // The manager heard message WEAPON_PUT_AWAY with weapon 5.
    CHECK(match.manager().turn.retreat_active == 1u);
}

TEST_CASE("a worm that has not shot drops its weapon without telling the manager", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    match.state.setup.weapons[5].starts_retreat = 1;
    worm.block.weapon = 5;
    send(match, MessageId::TURN_ENDS);
    CHECK(worm.block.weapon == 0u);
    CHECK(match.manager().turn.retreat_active == 0u);
    // A cooldown still running counts as a shot.
    worm.block.weapon = 5;
    worm.block.shots = 0;
    worm.block.repeat_count = 1;
    send(match, MessageId::TURN_ENDS);
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.repeat_count == 0u);
    CHECK(match.manager().turn.retreat_active == 1u);
}

TEST_CASE("a worm aiming when its turn ends stops aiming", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    send(match, MessageId::TURN_ENDS);
    CHECK(state_of(worm) == WormState::IDLE);
}

TEST_CASE("a worm ending its turn on the rope lets go by the scheme's control rules", "[worm turn]") {
    struct LetGo {
        std::uint8_t rules;
        std::int32_t version;
        std::int32_t health;
        bool moving;
        WormState expected;
    };

    const std::array cases{
        LetGo{0, 400, 100, true, WormState::FLYING},
        LetGo{0, 400, 100, false, WormState::IDLE},
        // From logic version 487 a worm without health always lets go.
        LetGo{5, 487, 0, true, WormState::FLYING},
        LetGo{5, 487, 0, false, WormState::IDLE},
        // From rules 4 a living worm holds on; below, it stands once still.
        LetGo{4, 487, 100, true, WormState::NINJA_ROPE},
        LetGo{5, 400, 0, true, WormState::NINJA_ROPE},
        LetGo{2, 487, 100, true, WormState::NINJA_ROPE},
        LetGo{2, 487, 100, false, WormState::IDLE},
    };

    for (const LetGo& entry : cases) {
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        match.state.setup.control_rules = entry.rules;
        match.state.settings.logic_version = entry.version;
        match.record(1, 1).health = entry.health;
        worm.entity.block.state = std::to_underlying(WormState::NINJA_ROPE);
        worm.block.rope_used = 3;

        if (entry.moving) {
            worm.entity.block.speed_y = Fixed::from_int(1);
        }

        send(match, MessageId::TURN_ENDS);
        CAPTURE(entry.rules, entry.version, entry.health, entry.moving);
        CHECK(state_of(worm) == entry.expected);
        // Under the plain rules the weapon move's flag goes with the turn.
        CHECK(worm.block.rope_used == (entry.rules == 0 ? 0 : 3));
    }
}

TEST_CASE("message CELEBRATE ends the round and the worm celebrates", "[worm turn]") {
    struct Celebration {
        std::uint8_t rules;
        WormState state;
        WormState expected;
    };

    const std::array cases{
        Celebration{0, WormState::WALKING, WormState::IDLE},
        Celebration{0, WormState::AWAITING_SPAWN, WormState::AWAITING_SPAWN},
        // From rules 5 a worm keeps the rope, from rules 9 the bungee too.
        Celebration{5, WormState::NINJA_ROPE, WormState::NINJA_ROPE},
        Celebration{5, WormState::BUNGEE, WormState::IDLE},
        Celebration{9, WormState::BUNGEE, WormState::BUNGEE},
        Celebration{9, WormState::WALKING, WormState::IDLE},
    };

    for (const Celebration& entry : cases) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = match.worm(1, 1);
        match.state.setup.control_rules = entry.rules;
        worm.entity.block.state = std::to_underlying(entry.state);
        send(match, MessageId::CELEBRATE);
        CAPTURE(entry.rules, entry.state);
        CHECK(worm.block.lost_control == 1u);
        CHECK(worm.block.celebrating == 1u);
        CHECK(state_of(worm) == entry.expected);
    }
}

TEST_CASE("message ARM_POSITION_LOCK arms the position lock and CAPTURE_POSITION_LOCK takes hold where the worm is",
          "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.position_lock_progress = 5000;
    send(match, MessageId::ARM_POSITION_LOCK);
    CHECK(block.position_lock_state == PositionLock::ARMED);
    CHECK(block.position_lock_progress == 0);
    // Armed already, the progress goes on.
    block.position_lock_progress = 3000;
    send(match, MessageId::ARM_POSITION_LOCK);
    CHECK(block.position_lock_progress == 3000);
    send(match, MessageId::CAPTURE_POSITION_LOCK);
    CHECK(block.position_lock_state == PositionLock::HOLDING);
    CHECK(block.position_lock_x == worm.entity.block.x.raw());
    CHECK(block.position_lock_y == worm.entity.block.y.raw());
    // Holding, it keeps the place it took.
    const std::int32_t held_x = block.position_lock_x;
    worm.entity.block.x += Fixed::from_int(10);
    send(match, MessageId::CAPTURE_POSITION_LOCK);
    CHECK(block.position_lock_x == held_x);
}

TEST_CASE("message SWIM puts the worm in the water and LEAVE_WATER takes it out", "[worm turn]") {
    TestMatch match({2});
    time_sprites(match.state);
    const Worm& worm = match.worm(1, 1);
    Worm& owned = add_owned_worm(match);
    send(match, MessageId::SWIM);
    CHECK(state_of(worm) == WormState::SWIMMING);
    send(match, MessageId::LEAVE_WATER);
    CHECK(state_of(worm) == WormState::IDLE);
    // A worm out of the water passes 42 on.
    owned.entity.block.state = std::to_underlying(WormState::SWIMMING);
    send(match, MessageId::LEAVE_WATER);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(state_of(owned) == WormState::IDLE);
}

TEST_CASE("message SURRENDER stands a worm whose turn runs or who aims, and passes on otherwise", "[worm turn]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    Worm& owned = add_owned_worm(match);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    match.record(1, 1).turn_running = 1;
    send(match, MessageId::SURRENDER);
    CHECK(state_of(worm) == WormState::IDLE);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    send(match, MessageId::SURRENDER);
    CHECK(state_of(worm) == WormState::IDLE);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    owned.entity.block.state = std::to_underlying(WormState::WALKING);
    match.record(1, 2).turn_running = 1;
    send(match, MessageId::SURRENDER);
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK(state_of(owned) == WormState::IDLE);
}

TEST_CASE("message TURN_STARTED clears the turn's poison marks and snaps a pending aim", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.burst_strikes = 1;
    block.batted = 1;
    block.poisoned_by = 3;
    block.facing_right = 1;
    block.poison_applied = 4;
    block.aim_angle = 0x3000;
    send(match, MessageId::TURN_STARTED);
    CHECK(block.burst_strikes == 0);
    CHECK(block.batted == 0u);
    CHECK(block.poisoned_by == 0u);
    CHECK(block.facing_right == 0);
    CHECK(block.poison_applied == 0u);
    CHECK(block.aim_angle == 0x3000);

    // The game's quarters.
    struct Snap {
        std::int32_t angle;
        std::int32_t snapped;
    };

    const std::array cases{Snap{0x3FFF, 0x8000},  Snap{0x4000, 0},       Snap{0x7FFF, 0},
                           Snap{0x8000, 0x10000}, Snap{0xBFFF, 0x10000}, Snap{0xC000, 0x8000}};
    for (const Snap& entry : cases) {
        block.aim_snap = 1;
        block.aim_angle = entry.angle;
        send(match, MessageId::TURN_STARTED);
        CAPTURE(entry.angle);
        CHECK(block.aim_angle == entry.snapped);
        CHECK(block.aim_snap == 0);
    }
}

TEST_CASE("message WORM_TURN_OVER clears the poison marks for logic versions 78 to 82 and passes on", "[worm turn]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    Worm& owned = add_owned_worm(match);

    struct Version {
        std::int32_t version;
        std::uint32_t poisoned_by;
    };

    const std::array cases{Version{77, 3}, Version{78, 0}, Version{82, 0}, Version{83, 3}};
    for (const Version& entry : cases) {
        match.state.settings.logic_version = entry.version;
        worm.block.poisoned_by = 3;
        owned.block.poisoned_by = 3;
        send(match, MessageId::WORM_TURN_OVER);
        CAPTURE(entry.version);
        CHECK(worm.block.poisoned_by == entry.poisoned_by);
        CHECK(owned.block.poisoned_by == entry.poisoned_by);
    }
}

TEST_CASE("message HEALTH_DROP takes sudden death's toll, never below 1", "[worm turn]") {
    struct Toll {
        std::int32_t health;
        std::int32_t toll;
        std::int32_t left;
    };

    // A negative toll takes the worm down to 1 at once.
    const std::array cases{Toll{50, 20, 30}, Toll{50, 60, 1}, Toll{50, 0, 50}, Toll{50, -1, 1}, Toll{1, -1, 1}};
    for (const Toll& entry : cases) {
        TestMatch match({1});
        match.record(1, 1).health = entry.health;
        send(match, MessageId::HEALTH_DROP, {entry.toll});
        CAPTURE(entry.health, entry.toll);
        CHECK(match.record(1, 1).health == entry.left);
    }
}

TEST_CASE("messages RETREAT_STARTS and RETREAT_ENDS suspend and resume the charge", "[worm turn]") {
    TestMatch match({1});
    send(match, MessageId::RETREAT_STARTS);
    CHECK(match.worm(1, 1).block.charge_suspended == 1u);
    send(match, MessageId::RETREAT_ENDS);
    CHECK(match.worm(1, 1).block.charge_suspended == 0u);
}

TEST_CASE("message POISON takes the poison's toll at the turn's end, never below 1", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    WormRecord& record = match.record(1, 1);
    record.health = 50;
    block.poison = 10;
    send(match, MessageId::POISON);
    CHECK(record.health == 40);
    CHECK(block.poison_applied == 10u);
    // Already taken this turn.
    send(match, MessageId::POISON);
    CHECK(record.health == 40);
    block.poison_applied = 0;
    block.poison = 60;
    send(match, MessageId::POISON);
    CHECK(record.health == 1);
    block.poison_applied = 0;
    send(match, MessageId::POISON);
    CHECK(record.health == 1);
}

TEST_CASE("before logic version 392 the poison's toll is taken every time", "[worm turn]") {
    TestMatch match({1});
    match.state.settings.logic_version = 391;
    match.record(1, 1).health = 50;
    match.worm(1, 1).block.poison = 10;
    send(match, MessageId::POISON);
    send(match, MessageId::POISON);
    CHECK(match.record(1, 1).health == 30);
    CHECK(match.worm(1, 1).block.poison_applied == 0u);
}

TEST_CASE("a swimming worm or one without poison takes no toll", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    send(match, MessageId::POISON);
    CHECK(match.record(1, 1).health == 100);
    worm.block.poison = 10;
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    send(match, MessageId::POISON);
    CHECK(match.record(1, 1).health == 100);
}

TEST_CASE("messages COLLAPSE and COLLAPSE_DEAD mark how the worm will land", "[worm turn]") {
    TestMatch match({1});
    send(match, MessageId::COLLAPSE);
    CHECK(match.worm(1, 1).block.landing_kind == LandingKind::FALLEN);
    send(match, MessageId::COLLAPSE_DEAD);
    CHECK(match.worm(1, 1).block.landing_kind == LandingKind::DEAD);
}

TEST_CASE("message LOSE_ALL_HEALTH takes all the worm's health even while damage is held back", "[worm turn]") {
    TestMatch match({1});
    match.state.data.random.score_spending_blocked = 1;
    send(match, MessageId::LOSE_ALL_HEALTH);
    CHECK(match.record(1, 1).health == 0);
}

TEST_CASE("message SHOW_DAMAGE shows the turn's damage figure", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    hold_handles(match);
    // Without damage there is nothing to show.
    block.health_popup_progress = 0x1000;
    send(match, MessageId::SHOW_DAMAGE);
    CHECK(block.health_popup_active == 0);
    CHECK(block.health_popup_progress == 0x1000);
    CHECK_FALSE(camera_on_worm(match));

    match.record(1, 1).health = 75;
    match.record(1, 1).pending_damage = 25;
    block.damage_taken = 25;
    send(match, MessageId::SHOW_DAMAGE);
    CHECK(block.health_target == 75 << 16);
    CHECK(damage_figure(block) == "25");
    CHECK(block.health_popup_progress == 0);
    CHECK(block.health_popup_active == 1);
    CHECK(block.damage_taken == 0);
    CHECK(match.record(1, 1).pending_damage == 0u);
    CHECK(camera_on_worm(match));
}

TEST_CASE("message ACTIVATE activates the worm and CLOSE_WEAPON_CHOICE stops it aiming", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    send(match, MessageId::ACTIVATE);
    CHECK(worm.block.active == 1u);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    send(match, MessageId::CLOSE_WEAPON_CHOICE);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.active == 0u);
    send(match, MessageId::ACTIVATE);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    send(match, MessageId::CLOSE_WEAPON_CHOICE);
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK(worm.block.active == 0u);
}

TEST_CASE("message KEY_PRESSED starts the crate scan of the worm it names and passes on the others", "[worm turn]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    Worm& owned = add_owned_worm(match);
    send(match, MessageId::KEY_PRESSED, {1, 1});
    CHECK(worm.block.pickup_scan_pending == 1u);
    CHECK(owned.block.pickup_scan_pending == 0u);
    worm.block.pickup_scan_pending = 0;
    send(match, MessageId::KEY_PRESSED, {1, 2});
    CHECK(worm.block.pickup_scan_pending == 0u);
    CHECK(owned.block.pickup_scan_pending == 1u);
    owned.block.pickup_scan_pending = 0;
    send(match, MessageId::KEY_PRESSED, {2, 1});
    CHECK(worm.block.pickup_scan_pending == 0u);
    CHECK(owned.block.pickup_scan_pending == 0u);
}

TEST_CASE("message POISONED poisons the worm once per poison bit", "[worm turn]") {
    TestMatch match({2});
    const Worm& worm = match.worm(1, 1);
    const Worm& owned = add_owned_worm(match);
    // 5 health a turn, poison bit 4, from no team.
    send(match, MessageId::POISONED, {5, 4, 0});
    CHECK(worm.block.poison == 5u);
    CHECK(worm.block.poisoned_by == 4u);
    // It reacts: a draw and a line.
    CHECK(match.state.data.random.match_random == after_draws(1));
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(owned.block.poison == 0u);
    // The same bit again is passed on.
    send(match, MessageId::POISONED, {5, 4, 0});
    CHECK(worm.block.poison == 5u);
    CHECK(owned.block.poison == 5u);
    // Another bit adds to it.
    send(match, MessageId::POISONED, {3, 8, 0});
    CHECK(worm.block.poison == 8u);
    CHECK(worm.block.poisoned_by == 12u);
}

TEST_CASE("a swimming worm passes the poison on", "[worm turn]") {
    TestMatch match({2});
    Worm& worm = match.worm(1, 1);
    const Worm& owned = add_owned_worm(match);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    send(match, MessageId::POISONED, {5, 4, 0});
    CHECK(worm.block.poison == 0u);
    CHECK(owned.block.poison == 5u);
}

TEST_CASE("before logic version 83 every poisoning is bit 1", "[worm turn]") {
    TestMatch match({1});
    const WormBlock& block = match.worm(1, 1).block;
    match.state.settings.logic_version = 82;
    send(match, MessageId::POISONED, {5, 4, 0});
    CHECK(block.poisoned_by == 1u);
    send(match, MessageId::POISONED, {5, 8, 0});
    CHECK(block.poison == 5u);
}

TEST_CASE("message POISONED from a team past the roster is noted", "[worm turn]") {
    for (const std::int32_t source : {7, -1}) {
        TestMatch match({1});
        send(match, MessageId::POISONED, {5, 4, source});
        CAPTURE(source);
        CHECK(match.worm(1, 1).block.poison == 0u);
        CHECK(noted(match.state, "message POISONED from a team past the roster"));
    }
}

TEST_CASE("the poisoner's phasing spares the worm, its alliance read one team off", "[worm turn]") {
    // Teams 1, 2 and 3 in alliances 0, 1 and 2. WA.exe compares the team
    // records' alliance slots, each of which holds the previous team's
    // alliance; the first record's slot holds the turn's damage, 0 here.
    TestMatch match({1, 1, 1});
    Settings& settings = match.state.settings;
    const auto poison = [&](std::uint32_t team, std::int32_t source) {
        WormBlock& block = match.worm(team, 1).block;
        block.poison = 0;
        block.poisoned_by = 0;
        send(match, MessageId::POISONED, {5, 1, source}, team, 1);
        return block.poison;
    };
    settings.friendly_phasing = Phasing::DAMAGE;
    CHECK(poison(2, 2) == 0u);
    CHECK(poison(2, 3) == 5u);
    settings.friendly_phasing = Phasing::NONE;
    settings.enemy_phasing = Phasing::DAMAGE;
    CHECK(poison(2, 3) == 0u);
    CHECK(poison(2, 2) == 5u);
    // Team 2 poisoning team 1 compares team 1's alliance, 0, with the turn's
    // damage: friends.
    settings.enemy_phasing = Phasing::NONE;
    settings.friendly_phasing = Phasing::DAMAGE;
    CHECK(poison(1, 2) == 0u);
}

TEST_CASE("a crate other than a health crate leaves the poison", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.poison = 5;
    send(match, MessageId::CRATE_COLLECTED, {1, 1, 1});
    CHECK(block.poison == 5u);
}

TEST_CASE("under cure scope 0 a health crate cures only its taker", "[worm turn]") {
    TestMatch match({2});
    time_sprites(match.state);
    Worm& worm = match.worm(1, 1);
    Worm& owned = add_owned_worm(match);
    match.state.settings.cure_scope = CureScope::TAKER;
    const auto poison_both = [&] {
        worm.block.poison = 5;
        worm.block.poisoned_by = 4;
        worm.block.poison_applied = 2;
        owned.block.poison = 5;
    };
    poison_both();
    send(match, MessageId::CRATE_COLLECTED, {1, 1, 2});
    CHECK(worm.block.poison == 0u);
    CHECK(worm.block.poisoned_by == 0u);
    CHECK(worm.block.poison_applied == 0u);
    CHECK(owned.block.poison == 5u);
    // Another worm's crate is passed on.
    poison_both();
    send(match, MessageId::CRATE_COLLECTED, {1, 2, 2});
    CHECK(worm.block.poison == 5u);
    CHECK(owned.block.poison == 0u);
    poison_both();
    send(match, MessageId::CRATE_COLLECTED, {2, 1, 2});
    CHECK(worm.block.poison == 5u);
    CHECK(owned.block.poison == 5u);
}

TEST_CASE("under cure scope 1 a health crate cures its taker's team", "[worm turn]") {
    TestMatch match({2, 1});
    time_sprites(match.state);
    match.state.settings.cure_scope = CureScope::TEAM;
    WormBlock& block = match.worm(1, 1).block;
    block.poison = 5;
    send(match, MessageId::CRATE_COLLECTED, {2, 1, 2});
    CHECK(block.poison == 5u);
    send(match, MessageId::CRATE_COLLECTED, {1, 2, 2});
    CHECK(block.poison == 0u);
}

TEST_CASE("under cure scope 2 a health crate cures its taker's alliance", "[worm turn]") {
    TestMatch match({1, 1, 1});
    time_sprites(match.state);
    match.set_alliance(3, 0);
    match.state.settings.cure_scope = CureScope::ALLIANCE;
    WormBlock& block = match.worm(1, 1).block;
    block.poison = 5;

    for (const std::int32_t team : {2, 0, 7}) {
        send(match, MessageId::CRATE_COLLECTED, {team, 1, 2});
        CAPTURE(team);
        CHECK(block.poison == 5u);
    }

    send(match, MessageId::CRATE_COLLECTED, {3, 1, 2});
    CHECK(block.poison == 0u);
}

TEST_CASE("cure scope -1, or one past the alliance, cures nobody", "[worm turn]") {
    // 3 is outside the named set.
    for (const CureScope scope : {CureScope::NOBODY, static_cast<CureScope>(3)}) {
        TestMatch match({1});
        match.state.settings.cure_scope = scope;
        match.worm(1, 1).block.poison = 5;
        send(match, MessageId::CRATE_COLLECTED, {1, 1, 2});
        CAPTURE(scope);
        CHECK(match.worm(1, 1).block.poison == 5u);
    }
}

TEST_CASE("a cured worm plays the cure by logic version and state", "[worm turn]") {
    struct Cure {
        std::int32_t version;
        WormState state;
        bool plays;
    };

    // From 95 the cure always plays; from 134 only on a worm standing idle.
    const std::array cases{Cure{94, WormState::IDLE, false},    Cure{95, WormState::WALKING, true},
                           Cure{133, WormState::WALKING, true}, Cure{134, WormState::WALKING, false},
                           Cure{134, WormState::IDLE, true},    Cure{134, WormState::IDLE_BLOCKED, true}};
    for (const Cure& entry : cases) {
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = match.worm(1, 1);
        match.state.settings.logic_version = entry.version;
        worm.entity.block.state = std::to_underlying(entry.state);
        worm.animation.glyph = 185;
        worm.block.poison = 5;
        send(match, MessageId::CRATE_COLLECTED, {1, 1, 2});
        CAPTURE(entry.version, entry.state);
        CHECK(worm.animation.glyph == (entry.plays ? 0x80012D : 185));
        CHECK(worm.block.poison == 0u);
    }

    // A worm that was not poisoned plays nothing.
    TestMatch match({1});
    time_sprites(match.state);
    match.worm(1, 1).animation.glyph = 185;
    send(match, MessageId::CRATE_COLLECTED, {1, 1, 2});
    CHECK(match.worm(1, 1).animation.glyph == 185);
}

TEST_CASE("message FOCUS_WORMS turns the camera to the worm", "[worm turn]") {
    TestMatch match({1});
    hold_handles(match);
    send(match, MessageId::FOCUS_WORMS);
    CHECK(camera_on_worm(match));
}

TEST_CASE("message SCALES_OF_JUSTICE sets the health the display eases to", "[worm turn]") {
    TestMatch match({1});
    match.record(1, 1).health = 60;
    send(match, MessageId::SCALES_OF_JUSTICE);
    CHECK(match.worm(1, 1).block.health_target == 60 << 16);
}

TEST_CASE("message ROUND_END_BEGINS gives back a placement the worm owed", "[worm turn]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    std::int32_t& placements = match.state.data.teams.inventories[0].counts[40];
    placements = 2;
    block.placement_owed = 1;
    send(match, MessageId::ROUND_END_BEGINS);
    CHECK(placements == 1);
    CHECK(block.placement_owed == 0);
    // Never below none.
    placements = 0;
    block.placement_owed = 1;
    send(match, MessageId::ROUND_END_BEGINS);
    CHECK(placements == 0);
    CHECK(block.placement_owed == 0);
    // Nothing owed, nothing given.
    placements = 3;
    send(match, MessageId::ROUND_END_BEGINS);
    CHECK(placements == 3);
}

TEST_CASE("message TIMEOUT drops the worm's weapon", "[worm turn]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    worm.block.weapon = 5;
    send(match, MessageId::TIMEOUT);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.weapon == 0u);
}

TEST_CASE("a worm leaving the match gives back its handle, stops its turn and leaves the world", "[worm turn]") {
    TestMatch match({2});
    hold_handles(match);
    const ObjectId id = match.worm_id(1, 1);
    match.record(1, 1).turn_running = 1;
    destroy(match, 1, 1);
    const HandleRegistry& registry = match.state.data.handles;
    CHECK(registry.free_slot_count == 1u);
    CHECK(registry.free_slots[0] == 7u);
    CHECK(registry.handle_to_slot[7] == 0xFFFFFFFFu);
    CHECK(registry.next_handle == 1u);
    CHECK(match.record(1, 1).turn_running == 0u);
    CHECK(match.state.objects.at(id).removed);
    CHECK_FALSE(match.state.world.entities.index_of(id).has_value());
    CHECK_FALSE(match.state.world.layers[2].index_of(id).has_value());
}

TEST_CASE("a drowning worm that leaves the match is no longer counted", "[worm turn]") {
    TestMatch match({2});
    match.state.transient.drowning_worms = 2;
    match.worm(1, 1).block.drowning_counted = 1;
    destroy(match, 1, 1);
    CHECK(match.state.transient.drowning_worms == 1);
    destroy(match, 1, 2);
    CHECK(match.state.transient.drowning_worms == 1);
}

TEST_CASE("a worm leaving the match takes its first slot out of its team's bags", "[worm turn]") {
    using Bag = std::initializer_list<std::int32_t>;

    struct Bags {
        Bag worm_bag;
        Bag used;
    };

    const auto fill = [](TeamBlock& block, const Bags& bags) {
        std::ranges::copy(bags.worm_bag, block.worm_bag.begin());
        block.worm_bag_count = static_cast<std::int32_t>(bags.worm_bag.size());
        std::ranges::copy(bags.used, block.used_worm_bag.begin());
        block.used_worm_bag_count = static_cast<std::int32_t>(bags.used.size());
    };
    const auto holds = [](const TeamBlock& block, const Bags& bags) {
        return std::ranges::equal(std::span(block.worm_bag).first(static_cast<std::size_t>(block.worm_bag_count)),
                                  bags.worm_bag) &&
               std::ranges::equal(
                   std::span(block.used_worm_bag).first(static_cast<std::size_t>(block.used_worm_bag_count)),
                   bags.used);
    };
    SECTION("from the bag still to draw from, its first slot only") {
        TestMatch match({3});
        fill(match.team(1).block, {{1, 2, 3, 2}, {2}});
        destroy(match, 1, 2);
        CHECK(holds(match.team(1).block, {{1, 3, 2}, {2}}));
    }

    SECTION("from the drawn bag when the other has none") {
        TestMatch match({3});
        fill(match.team(1).block, {{1, 3}, {3, 2, 2}});
        destroy(match, 1, 2);
        CHECK(holds(match.team(1).block, {{1, 3}, {3, 2}}));
    }

    SECTION("an emptied bag takes the drawn slots back") {
        TestMatch match({3});
        fill(match.team(1).block, {{1}, {2, 3}});
        destroy(match, 1, 1);
        CHECK(holds(match.team(1).block, {{2, 3}, {}}));
    }

    SECTION("before logic version 93 the bags stay as they are") {
        TestMatch match({3});
        match.state.settings.logic_version = 92;
        fill(match.team(1).block, {{1, 2}, {3}});
        destroy(match, 1, 2);
        CHECK(holds(match.team(1).block, {{1, 2}, {3}}));
    }
}

TEST_CASE("a worm outside a team has no bags to leave", "[worm turn]") {
    TestMatch match({1});
    match.team(1).block.worm_bag[0] = 2;
    match.team(1).block.worm_bag_count = 1;
    Worm loose{};
    loose.block.team = 1;
    loose.block.slot = 2;
    loose.block.handle_slot = -1;
    const ObjectId id = match.state.objects.add(match.root, loose);
    Worm& worm = match.state.objects.get<Worm>(id);
    match.call(id, [&](auto&, MatchDelivery& delivery) { destroy_worm(worm, delivery); });
    CHECK(match.state.objects.at(id).removed);
    CHECK(match.team(1).block.worm_bag_count == 1);
    CHECK(match.team(1).block.worm_bag[0] == 2);
}

TEST_CASE("the tracked pairs forget a worm leaving the match", "[worm turn]") {
    // Worm 1 of team 2 is key 33 in the pairs.
    const auto leave = [](std::int8_t emulation_bucket, std::int32_t version) {
        TestMatch match({1, 1});
        match.state.settings.emulation_bucket = emulation_bucket;
        match.state.settings.logic_version = version;
        auto& pairs = match.state.tracked.emplace();
        pairs[3] = {.first_worm = 33, .second_worm = 33, .value = 9};
        pairs[4] = {.first_worm = 17, .second_worm = 18, .value = 1};
        pairs[25] = {.first_worm = 33, .second_worm = 17, .value = 2};
        destroy(match, 2, 1);
        return pairs;
    };
    // From emulation bucket 35 and logic version 59 all fifty pairs are looked at.
    const auto all = leave(35, 400);
    CHECK(all[3].first_worm == 0);
    CHECK(all[3].second_worm == 0);
    CHECK(all[3].value == 9u);
    CHECK(all[4].first_worm == 17);
    CHECK(all[4].second_worm == 18);
    CHECK(all[25].first_worm == 0);
    CHECK(all[25].second_worm == 17);

    // Otherwise the first twenty.
    for (const auto& pairs : {leave(34, 400), leave(35, 58)}) {
        CHECK(pairs[3].first_worm == 0);
        CHECK(pairs[25].first_worm == 33);
    }
}
