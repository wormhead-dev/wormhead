// SPDX-License-Identifier: GPL-3.0-or-later
// The worm and its weapon (worm_weapons.cc): the weapon messages (38, 39,
// 47..51), the aim, and the weapon states from taking aim to the pause
// between a burst's shots.
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>
#include <wh/math/random.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/camera.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <support/match_checks.hh>
#include <support/raw_payload.hh>
#include <support/test_match.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <optional>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::time_sprites;

namespace {

// The weapon kind the tests put in the worm's hand.
constexpr std::uint32_t HELD = 5;
constexpr auto HELD_WORD = static_cast<std::int32_t>(HELD);

// Changes the first shot of a charged or dropped weapon.
template <typename Change>
void change_first_shot(WeaponDef& weapon, Change change) {
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) { change(launch.shots.first_shot); });
}

// Sets a charged or dropped weapon's fixed power, in percent.
void set_fixed_power(WeaponDef& weapon, std::int32_t percent) {
    change_weapon_settings<LaunchSettings>(weapon,
                                           [&](LaunchSettings& launch) { launch.shots.fixed_power_percent = percent; });
}

// The first worm, active in its turn, holds weapon `held`; its definition
// is returned for the test to finish.
WeaponDef& arm(TestMatch& match, AimStyle aim_style, std::int32_t type = 0, std::int32_t options = 0) {
    time_sprites(match.state);
    WeaponDef& weapon = match.state.setup.weapons[HELD];
    weapon.aim_style = aim_style;
    weapon.type = type;
    weapon.options = options;
    WormBlock& block = match.worm(1, 1).block;
    block.weapon = HELD;
    block.has_turn = 1;
    block.active = 1;
    return weapon;
}

WeaponDef& arm(TestMatch& match, AimedType type, FiringMode mode = FiringMode{}) {
    return arm(match, AimStyle::AIMED, std::to_underlying(type), std::to_underlying(mode));
}

WeaponDef& arm(TestMatch& match, PlacedType type, PlacingMode mode) {
    return arm(match, AimStyle::PLACED, std::to_underlying(type), std::to_underlying(mode));
}

WeaponDef& arm(TestMatch& match, InPlaceType type) { return arm(match, AimStyle::IN_PLACE, std::to_underlying(type)); }

// f(worm, delivery) on the first worm, as its own code runs it.
template <typename F>
void as_worm(TestMatch& match, const F& f) {
    Worm& worm = match.worm(1, 1);
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

template <typename Result>
void run(TestMatch& match, Result (*work)(Worm&, MatchDelivery&)) {
    as_worm(match, [&](Worm& worm, MatchDelivery& delivery) { static_cast<void>(work(worm, delivery)); });
}

// A message straight to the first worm's weapon handler; whether it took it.
// The settings (47..51) name the team in word 0 and the worm in word 1.
bool send(TestMatch& match, MessageId id, std::initializer_list<std::int32_t> words = {}) {
    const Payload payload = payload_of(words);
    bool handled = false;
    as_worm(match, [&](Worm& worm, MatchDelivery& delivery) {
        handled = receive_weapon_message(worm, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE}, delivery);
    });
    return handled;
}

// The match generator's state after `draws` draws from 0 on frame 0.
std::uint32_t after_draws(int draws) {
    wh::math::MatchRandom random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(0);
    }

    return random.state();
}

// The secondary generator's state after `draws` plain steps from 0.
std::uint32_t after_secondary_draws(int draws) {
    wh::math::Lcg random(0);

    for (int draw = 0; draw < draws; ++draw) {
        random.next();
    }

    return random.state();
}

// Lines 2 to 4 wait on the message board, line 2 showing.
void fill_board(MatchState& state) {
    LineQueue& board = state.transient.lines;
    board.tail = 2;
    board.head = 5;
    board.state = LineState::HOLDING;
}

// The weapon's status line (message STATUS_LINE, kind 23) cleared the board down to
// the line showing and was written after it.
bool status_shown(const MatchState& state) {
    const LineQueue& board = state.transient.lines;
    return board.head == 3 && board.state == LineState::NONE;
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

// The projectile launcher, event listener 0x19, which owns the shots.
ObjectId add_launcher(TestMatch& match) {
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    return match.state.objects.add(match.root, listener);
}

// The projectile the shot spawned under the launcher, or null.
const Projectile* launched(TestMatch& match, ObjectId launcher) {
    for (const ObjectId child : match.state.objects.at(launcher).children.slots()) {
        if (const auto* const node = match.state.objects.find(child)) {
            if (const auto* const projectile = std::get_if<Projectile>(&node->kind)) {
                return projectile;
            }
        }
    }

    return nullptr;
}

// Message WEAPON_USED reached the worm's team, which then owes the weapon's
// ammunition: the shot left.
bool shot_left(TestMatch& match) { return match.team(1).block.ammo_owed != 0; }

}  // namespace

// ---- the weapon in hand and the messages ----

TEST_CASE("the weapon in hand is its kind's definition, none for kind 0 or a kind past the table", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    CHECK(weapon_in_hand(worm, match.state) == nullptr);
    worm.block.weapon = 1;
    CHECK(weapon_in_hand(worm, match.state) == &match.state.setup.weapons[1]);
    worm.block.weapon = 70;
    CHECK(weapon_in_hand(worm, match.state) == &match.state.setup.weapons[70]);
    worm.block.weapon = 71;
    CHECK(weapon_in_hand(worm, match.state) == nullptr);
}

TEST_CASE("the weapon handler takes the fire key, its release and the weapon settings, and leaves the rest",
          "[worm weapons]") {
    TestMatch match({1});

    for (const MessageId id : {MessageId::FIRE, MessageId::FIRE_RELEASED, MessageId::SET_FUSE, MessageId::SET_COUNT,
                               MessageId::SET_BOUNCE, MessageId::SET_TARGET, MessageId::SELECT_WEAPON}) {
        CAPTURE(id);
        CHECK(send(match, id));
    }

    for (const MessageId id : {MessageId::FRAME, MessageId::BACKFLIP, MessageId::END_TURN, MessageId::STEER_RIGHT,
                               MessageId::TURN_STARTS, MessageId::WEAPON_USED}) {
        CAPTURE(id);
        CHECK_FALSE(send(match, id));
    }

    // Without a weapon, and with no word naming the worm, nothing changed.
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
    CHECK(match.worm(1, 1).block.weapon == 0u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("weapon settings for another worm, or for a worm repeating its weapon, are ignored", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::REPEATED, PlacingMode::DROPPED);
    WormBlock& block = match.worm(1, 1).block;
    match.state.data.teams.inventories[0].counts[6] = 1;
    const auto send_all = [&](std::int32_t slot) {
        send(match, MessageId::SET_FUSE, {1, slot, 3});
        send(match, MessageId::SET_COUNT, {1, slot, 4});
        send(match, MessageId::SET_BOUNCE, {1, slot, 1});
        send(match, MessageId::SET_TARGET, {1, slot, 0x00050005, 1, 3});
        send(match, MessageId::SELECT_WEAPON, {1, slot, 6});
    };
    const auto unchanged = [&] {
        CHECK(block.fuse_setting == 0);
        CHECK(block.count_setting == 0);
        CHECK(block.bounce_setting == Bounce::LOW);
        CHECK(block.target_handle == 0);
        CHECK(block.weapon == HELD);
    };
    // Word 1 names the worm a setting is for.
    send_all(2);
    unchanged();
    // A worm firing the rest of a burst by itself takes no settings.
    block.repeat_count = 1;
    send_all(1);
    unchanged();
    block.repeat_count = 0;
    send_all(1);
    CHECK(block.fuse_setting == 3);
    CHECK(block.count_setting == 4);
    CHECK(block.bounce_setting == Bounce::HIGH);
    CHECK(block.target_handle == 3);
    CHECK(block.weapon == 6u);
}

// ---- message SET_FUSE: the fuse ----

TEST_CASE("message SET_FUSE sets the fuse in seconds less one, from 1 to 5 seconds", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    const WormBlock& block = match.worm(1, 1).block;

    for (const std::int32_t fuse : {0, 4, 2}) {
        send(match, MessageId::SET_FUSE, {1, 1, fuse});
        CHECK(block.fuse_setting == fuse);
    }

    for (const std::int32_t fuse : {-1, 5, 9}) {
        send(match, MessageId::SET_FUSE, {1, 1, fuse});
        CAPTURE(fuse);
        CHECK(block.fuse_setting == 2);
    }
}

TEST_CASE("a fuse or a count of any word is checked as WA.exe's wrapping sub and add check it", "[worm weapons]") {
    constexpr std::int32_t LOWEST = std::numeric_limits<std::int32_t>::min();
    constexpr std::int32_t HIGHEST = std::numeric_limits<std::int32_t>::max();
    TestMatch fused({1});
    arm(fused, AimStyle::AIMED);
    const WormBlock& fuse_block = fused.worm(1, 1).block;
    send(fused, MessageId::SET_FUSE, {1, 1, 2});

    for (const std::int32_t fuse : {LOWEST, HIGHEST}) {
        send(fused, MessageId::SET_FUSE, {1, 1, fuse});
        CAPTURE(fuse);
        CHECK(fuse_block.fuse_setting == 2);
    }

    TestMatch counted({1});
    arm(counted, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    const WormBlock& count_block = counted.worm(1, 1).block;
    send(counted, MessageId::SET_COUNT, {1, 1, 3});

    for (const std::int32_t count : {LOWEST, HIGHEST}) {
        send(counted, MessageId::SET_COUNT, {1, 1, count});
        CAPTURE(count);
        CHECK(count_block.count_setting == 3);
    }
}

TEST_CASE("with the scheme's long fuses the fuse goes up to 9 seconds", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 26;
    const WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::SET_FUSE, {1, 1, 8});
    CHECK(block.fuse_setting == 8);

    for (const std::int32_t fuse : {9, -1}) {
        send(match, MessageId::SET_FUSE, {1, 1, fuse});
        CHECK(block.fuse_setting == 8);
    }
}

TEST_CASE("from rules 27 long fuses start at 0 seconds, a fuse of -1, which is kept as it is", "[worm weapons]") {
    for (const int rules : {27, 30}) {
        CAPTURE(rules);
        TestMatch match({1});
        arm(match, AimStyle::AIMED);
        match.state.settings.long_fuses = true;
        match.state.settings.emulation_bucket = static_cast<std::int8_t>(rules);
        const WormBlock& block = match.worm(1, 1).block;
        send(match, MessageId::SET_FUSE, {1, 1, -1});
        CHECK(block.fuse_setting == -1);
        send(match, MessageId::SET_FUSE, {1, 1, 8});
        CHECK(block.fuse_setting == 8);
        send(match, MessageId::SET_FUSE, {1, 1, 9});
        CHECK(block.fuse_setting == 8);
    }
}

TEST_CASE("from rules 32 a fuse of -1 is kept as 255", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 32;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(match.worm(1, 1).block.fuse_setting == 255);
}

TEST_CASE("under rules 31 a long fuse of -1 steps the fuse on through five settings", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 31;
    WormBlock& block = match.worm(1, 1).block;
    block.fuse_setting = 4;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 0);
    block.fuse_setting = 1;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 2);
}

TEST_CASE("before logic version -1 any fuse is taken and -1 steps the fuse on", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    Settings& settings = match.state.settings;
    settings.logic_version = -2;
    WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::SET_FUSE, {1, 1, 7});
    CHECK(block.fuse_setting == 7);
    // Through five settings.
    block.fuse_setting = 4;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 0);
    block.fuse_setting = 2;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 3);
    // The step wraps as WA.exe's add does, and the remainder keeps its sign.
    block.fuse_setting = std::numeric_limits<std::int32_t>::max();
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == -3);
    // Through ten with long fuses.
    settings.long_fuses = true;
    settings.emulation_bucket = 26;
    block.fuse_setting = 9;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 0);
    block.fuse_setting = 5;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 6);
    // From rules 27 the -1 is kept.
    settings.emulation_bucket = 27;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == -1);
    // From rules 32 it is 255, long fuses or not.
    settings.long_fuses = false;
    settings.emulation_bucket = 40;
    send(match, MessageId::SET_FUSE, {1, 1, -1});
    CHECK(block.fuse_setting == 255);
}

TEST_CASE("the fuse's status line shows in the worm's turn, for a weapon that shows its fuse", "[worm weapons]") {
    TestMatch match({1});
    // A charged weapon whose first shot has no fuse of its own shows the
    // worm's.
    WeaponDef& weapon = arm(match, AimStyle::AIMED, 0, 3);
    WormBlock& block = match.worm(1, 1).block;
    fill_board(match.state);
    send(match, MessageId::SET_FUSE, {1, 1, 2});
    CHECK(status_shown(match.state));
    block.has_turn = 0;
    fill_board(match.state);
    send(match, MessageId::SET_FUSE, {1, 1, 3});
    CHECK(block.fuse_setting == 3);
    CHECK_FALSE(status_shown(match.state));
    block.has_turn = 1;
    change_first_shot(weapon, [](ShotConfig& shot) { shot.fuse_ms = 3000; });
    fill_board(match.state);
    send(match, MessageId::SET_FUSE, {1, 1, 1});
    CHECK(block.fuse_setting == 1);
    CHECK_FALSE(status_shown(match.state));
}

TEST_CASE("the fuse, the count and the bounce wait for a weapon in hand", "[worm weapons]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.has_turn = 1;

    for (const std::uint32_t weapon : {0u, 71u}) {
        CAPTURE(weapon);
        block.weapon = weapon;
        send(match, MessageId::SET_FUSE, {1, 1, 3});
        send(match, MessageId::SET_COUNT, {1, 1, 3});
        send(match, MessageId::SET_BOUNCE, {1, 1, 1});
        CHECK(block.fuse_setting == 0);
        CHECK(block.count_setting == 0);
        CHECK(block.bounce_setting == Bounce::LOW);
    }
}

// ---- message SET_COUNT: the count ----

TEST_CASE("message SET_COUNT sets how many, from 1 to 5", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    const WormBlock& block = match.worm(1, 1).block;

    for (const std::int32_t count : {1, 5, 3}) {
        send(match, MessageId::SET_COUNT, {1, 1, count});
        CHECK(block.count_setting == count);
    }

    for (const std::int32_t count : {0, 6, -1}) {
        send(match, MessageId::SET_COUNT, {1, 1, count});
        CAPTURE(count);
        CHECK(block.count_setting == 3);
    }
}

TEST_CASE("with long fuses the count goes up to 9, and up to 10 from rules 27", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    match.state.settings.long_fuses = true;
    match.state.settings.emulation_bucket = 26;
    const WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::SET_COUNT, {1, 1, 9});
    CHECK(block.count_setting == 9);
    send(match, MessageId::SET_COUNT, {1, 1, 10});
    CHECK(block.count_setting == 9);
    match.state.settings.emulation_bucket = 27;
    send(match, MessageId::SET_COUNT, {1, 1, 10});
    CHECK(block.count_setting == 10);
    send(match, MessageId::SET_COUNT, {1, 1, 11});
    CHECK(block.count_setting == 10);
}

TEST_CASE("the count is at most the team's ammunition of the weapon", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon_ammo = 3;
    send(match, MessageId::SET_COUNT, {1, 1, 5});
    CHECK(block.count_setting == 3);
    send(match, MessageId::SET_COUNT, {1, 1, 2});
    CHECK(block.count_setting == 2);
    // Without a count of ammunition (0 or less) the count is not held.
    block.weapon_ammo = 0;
    send(match, MessageId::SET_COUNT, {1, 1, 5});
    CHECK(block.count_setting == 5);
    block.weapon_ammo = -1;
    send(match, MessageId::SET_COUNT, {1, 1, 4});
    CHECK(block.count_setting == 4);
}

TEST_CASE("before logic version -1 any count is taken and -1 steps the count on", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    Settings& settings = match.state.settings;
    settings.logic_version = -2;
    WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::SET_COUNT, {1, 1, 7});
    CHECK(block.count_setting == 7);
    // Through five settings.
    block.count_setting = 4;
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 0);
    block.count_setting = 2;
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 3);
    // The stepped count is held to the ammunition too.
    block.weapon_ammo = 2;
    block.count_setting = 3;
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 2);
    block.weapon_ammo = 0;
    // Through nine with long fuses, ten from rules 27.
    settings.long_fuses = true;
    settings.emulation_bucket = 26;
    block.count_setting = 8;
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 0);
    settings.emulation_bucket = 27;
    block.count_setting = 8;
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 9);
    send(match, MessageId::SET_COUNT, {1, 1, -1});
    CHECK(block.count_setting == 0);
}

TEST_CASE("the count's status line shows in the worm's turn, for a weapon aimed at a target", "[worm weapons]") {
    TestMatch match({1});
    // A burst weapon (aim style 2) with a type aims at a target.
    WeaponDef& weapon = arm(match, PlacedType::REPEATED, PlacingMode::SET_DOWN);
    WormBlock& block = match.worm(1, 1).block;
    fill_board(match.state);
    send(match, MessageId::SET_COUNT, {1, 1, 2});
    CHECK(status_shown(match.state));
    block.has_turn = 0;
    fill_board(match.state);
    send(match, MessageId::SET_COUNT, {1, 1, 3});
    CHECK(block.count_setting == 3);
    CHECK_FALSE(status_shown(match.state));
    block.has_turn = 1;
    weapon.type = 0;
    fill_board(match.state);
    send(match, MessageId::SET_COUNT, {1, 1, 4});
    CHECK(block.count_setting == 4);
    CHECK_FALSE(status_shown(match.state));
}

// ---- message SET_BOUNCE: the bounce ----

TEST_CASE("message SET_BOUNCE sets the bounce, and -1 toggles it", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::AIMED);
    const WormBlock& block = match.worm(1, 1).block;
    const std::array<std::pair<std::int32_t, std::int32_t>, 6> steps{
        {{1, 1}, {-1, 0}, {-1, 1}, {0, 0}, {5, 5}, {-1, 4}}};

    for (const auto& [bounce, expected] : steps) {
        send(match, MessageId::SET_BOUNCE, {1, 1, bounce});
        CHECK(block.bounce_setting == static_cast<Bounce>(expected));
    }
}

TEST_CASE("the bounce's status line shows in the worm's turn, for a weapon that shows its bounce", "[worm weapons]") {
    TestMatch match({1});
    // A charged weapon whose first shot bounces (kind 2) with no bounce of
    // its own shows the worm's.
    WeaponDef& weapon = arm(match, AimStyle::AIMED, 0, 3);
    change_first_shot(weapon, [](ShotConfig& shot) { shot.flight = Flight::BALLISTIC; });
    WormBlock& block = match.worm(1, 1).block;
    fill_board(match.state);
    send(match, MessageId::SET_BOUNCE, {1, 1, 1});
    CHECK(status_shown(match.state));
    block.has_turn = 0;
    fill_board(match.state);
    send(match, MessageId::SET_BOUNCE, {1, 1, 0});
    CHECK(block.bounce_setting == Bounce::LOW);
    CHECK_FALSE(status_shown(match.state));
    block.has_turn = 1;
    change_first_shot(weapon, [](ShotConfig& shot) { shot.flight = Flight::NONE; });
    fill_board(match.state);
    send(match, MessageId::SET_BOUNCE, {1, 1, 1});
    CHECK(block.bounce_setting == Bounce::HIGH);
    CHECK_FALSE(status_shown(match.state));
}

// ---- message SET_TARGET: the target ----

TEST_CASE("message SET_TARGET aims at a point packed in two signed 16-bit words, with a direction and a handle",
          "[worm weapons]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.has_turn = 1;
    // x 300 in the low word, y -20 in the high one.
    send(match, MessageId::SET_TARGET, {1, 1, static_cast<std::int32_t>(0xFFEC012Cu), -1, 18});
    CHECK(block.target_x == 300 * 0x10000);
    CHECK(block.target_y == -20 * 0x10000);
    CHECK(block.target_direction == -1);
    CHECK(block.target_handle == 18);
    // x -10, y 16.
    send(match, MessageId::SET_TARGET, {1, 1, 0x0010FFF6, 1, 1});
    CHECK(block.target_x == -10 * 0x10000);
    CHECK(block.target_y == 16 * 0x10000);
    CHECK(block.target_direction == 1);
    CHECK(block.target_handle == 1);
}

TEST_CASE("a target before the turn's last shot looks at the worm", "[worm weapons]") {
    const auto looked_at = [](std::int32_t shots, std::int32_t shot_limit) {
        TestMatch match({1});
        WormBlock& block = match.worm(1, 1).block;
        block.has_turn = 1;
        block.shots = shots;
        block.shot_limit = shot_limit;
        send(match, MessageId::SET_TARGET, {1, 1, 0x00050005, 1, 3});
        const auto& boxes = match.state.transient.camera_focus.by_reason;
        return std::ranges::any_of(boxes, [](const FocusBox& box) { return box.used != 0; });
    };
    CHECK(looked_at(1, 2));
    CHECK_FALSE(looked_at(0, 2));
}

TEST_CASE("a worm out of its turn takes no target", "[worm weapons]") {
    TestMatch match({1});
    const WormBlock& block = match.worm(1, 1).block;
    send(match, MessageId::SET_TARGET, {1, 1, 0x00050005, 1, 3});
    CHECK(block.target_x == 0);
    CHECK(block.target_y == 0);
    CHECK(block.target_direction == 0);
    CHECK(block.target_handle == 0);
}

TEST_CASE("a target needs a direction of -1 or 1 and a handle from 1 to 18", "[worm weapons]") {
    TestMatch match({1});
    WormBlock& block = match.worm(1, 1).block;
    block.has_turn = 1;
    const auto taken = [&](std::int32_t direction, std::int32_t handle) {
        block.target_handle = 99;
        send(match, MessageId::SET_TARGET, {1, 1, 0x00050005, direction, handle});
        return block.target_handle == handle;
    };
    CHECK(taken(1, 1));
    CHECK(taken(-1, 18));
    CHECK_FALSE(taken(0, 3));
    CHECK_FALSE(taken(2, 3));
    CHECK_FALSE(taken(-2, 3));
    // The most negative direction stays negative through the absolute value.
    CHECK_FALSE(taken(std::numeric_limits<std::int32_t>::min(), 3));
    CHECK_FALSE(taken(1, 0));
    CHECK_FALSE(taken(1, 19));
}

TEST_CASE("from rules 33 a worm partway through a limited weapon's shots may aim at handle 0", "[worm weapons]") {
    const auto takes_handle_0 = [](std::int32_t version, std::int32_t shot_limit, std::int32_t shots) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        WormBlock& block = match.worm(1, 1).block;
        block.has_turn = 1;
        block.shot_limit = shot_limit;
        block.shots = shots;
        block.target_handle = 99;
        send(match, MessageId::SET_TARGET, {1, 1, 0x00050005, 1, 0});
        return block.target_handle == 0;
    };
    CHECK(takes_handle_0(33, 2, 1));
    CHECK_FALSE(takes_handle_0(32, 2, 1));
    CHECK_FALSE(takes_handle_0(33, 0, 1));
    CHECK_FALSE(takes_handle_0(33, 2, 0));
}

TEST_CASE("before logic version -1 any target is taken", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = -2;
    WormBlock& block = match.worm(1, 1).block;
    block.has_turn = 1;
    send(match, MessageId::SET_TARGET, {1, 1, 0x00050005, 5, 40});
    CHECK(block.target_x == 5 * 0x10000);
    CHECK(block.target_direction == 5);
    CHECK(block.target_handle == 40);
}

// ---- message SELECT_WEAPON: the weapon ----

namespace {

// The aim after message SELECT_WEAPON hands the worm weapon `held` of the given aim
// style and type.
std::int32_t aim_after_taking(AimStyle aim_style, std::int32_t type, bool limits_off, std::int32_t angle) {
    TestMatch match({1});
    WeaponDef& weapon = match.state.setup.weapons[HELD];
    weapon.aim_style = aim_style;
    weapon.type = type;
    match.state.settings.aim_limits_off = limits_off;
    match.worm(1, 1).block.aim_angle = angle;
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD});
    return match.worm(1, 1).block.aim_angle;
}

}  // namespace

TEST_CASE("message SELECT_WEAPON hands the worm a weapon with its team's ammunition of it", "[worm weapons]") {
    TestMatch match({1});
    WeaponDef& weapon = match.state.setup.weapons[HELD];
    weapon.aim_style = AimStyle::AIMED;
    weapon.type = 1;
    weapon.shot_limit = 2;
    match.state.data.teams.inventories[0].counts[HELD] = 3;
    WormBlock& block = match.worm(1, 1).block;
    block.aim_shown = 1;
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD});
    CHECK(block.weapon == HELD);
    CHECK(block.weapon_ammo == 3);
    CHECK(block.aim_shown == 0u);
    // The definition's shot limit limits the turn's shots.
    CHECK(block.shot_limit == 2);
    // Not announced: the worm stands as it stood.
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("a worm in a weapon move keeps its weapon before rules 26, and from rules 28 unless it used a rope this turn",
          "[worm weapons]") {
    const auto taken = [](std::int32_t version, std::int32_t moving, std::int32_t flag) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        WormBlock& block = match.worm(1, 1).block;
        block.rope_flying = moving;
        block.rope_used = flag;
        send(match, MessageId::SELECT_WEAPON, {1, 1, 6});
        return block.weapon == 6u;
    };
    CHECK(taken(25, 0, 0));
    CHECK_FALSE(taken(25, 1, 0));
    CHECK(taken(26, 1, 0));
    CHECK(taken(27, 1, 0));
    CHECK_FALSE(taken(28, 1, 0));
    CHECK(taken(28, 1, 1));
}

TEST_CASE("a worm whose turn's shooting has begun keeps its weapon", "[worm weapons]") {
    const auto taken = [](auto prepare) {
        TestMatch match({1});
        prepare(match);
        send(match, MessageId::SELECT_WEAPON, {1, 1, 6});
        return match.worm(1, 1).block.weapon == 6u;
    };
    CHECK(taken([](TestMatch&) {}));
    CHECK_FALSE(taken([](TestMatch& match) { match.record(1, 1).turn_running = 1; }));
    CHECK_FALSE(taken([](TestMatch& match) { match.worm(1, 1).block.shots = 1; }));
    // The shots of a turn that has ended (-1) do not count.
    CHECK(taken([](TestMatch& match) { match.worm(1, 1).block.shots = -1; }));
    CHECK_FALSE(taken([](TestMatch& match) { match.worm(1, 1).block.turn_ending = 1; }));
}

TEST_CASE("a weapon past the table is reported and not taken", "[worm weapons]") {
    for (const std::int32_t kind : {-1, 71}) {
        CAPTURE(kind);
        TestMatch match({1});
        send(match, MessageId::SELECT_WEAPON, {1, 1, kind});
        CHECK(match.worm(1, 1).block.weapon == 0u);
        CHECK(noted(match.state, "message SELECT_WEAPON with a weapon past the table"));
    }

    TestMatch match({1});
    send(match, MessageId::SELECT_WEAPON, {1, 1, 70});
    CHECK(match.worm(1, 1).block.weapon == 70u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a weapon aimed at a target brings the count down to the ammunition", "[worm weapons]") {
    const auto count_after = [](AimStyle aim_style, std::int32_t type, std::int32_t ammo, std::int32_t count) {
        TestMatch match({1});
        WeaponDef& weapon = match.state.setup.weapons[HELD];
        weapon.aim_style = aim_style;
        weapon.type = type;
        match.state.data.teams.inventories[0].counts[HELD] = ammo;
        match.worm(1, 1).block.count_setting = count;
        send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD});
        return match.worm(1, 1).block.count_setting;
    };
    CHECK(count_after(AimStyle::PLACED, 1, 3, 5) == 3);
    CHECK(count_after(AimStyle::PLACED, 1, 3, 2) == 2);
    CHECK(count_after(AimStyle::PLACED, 1, 0, 5) == 5);
    // Weapons not aimed at a target keep the count.
    CHECK(count_after(AimStyle::PLACED, 0, 3, 5) == 5);
    CHECK(count_after(AimStyle::AIMED, 1, 3, 5) == 5);
}

TEST_CASE("taking a weapon of aim style 1 type 10 keeps the aim between a quarter and three quarters",
          "[worm weapons]") {
    CHECK(aim_after_taking(AimStyle::AIMED, 10, false, 0x1000) == 0x4000);
    CHECK(aim_after_taking(AimStyle::AIMED, 10, false, 0xF000) == 0xC000);
    CHECK(aim_after_taking(AimStyle::AIMED, 10, false, 0x8000) == 0x8000);
    // Unless the scheme turns the limits off; other types have none.
    CHECK(aim_after_taking(AimStyle::AIMED, 10, true, 0x1000) == 0x1000);
    CHECK(aim_after_taking(AimStyle::AIMED, 9, false, 0x1000) == 0x1000);
}

TEST_CASE("taking a weapon of aim style 4 type 2 keeps the aim between a half and 0xD999", "[worm weapons]") {
    CHECK(aim_after_taking(AimStyle::IN_PLACE, 2, false, 0) == 0x8000);
    CHECK(aim_after_taking(AimStyle::IN_PLACE, 2, false, 0xF000) == 0xD999);
    CHECK(aim_after_taking(AimStyle::IN_PLACE, 2, true, 0) == 0);
    CHECK(aim_after_taking(AimStyle::IN_PLACE, 3, false, 0) == 0);
    // The other aim styles have no limits.
    CHECK(aim_after_taking(AimStyle::PLACED, 10, false, 0x1000) == 0x1000);
}

TEST_CASE("a weapon of aim style 0 is taken without a word", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::NONE);
    match.worm(1, 1).block.weapon = 0;
    hold_handles(match);
    fill_board(match.state);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    CHECK(match.worm(1, 1).block.weapon == HELD);
    CHECK_FALSE(status_shown(match.state));
    CHECK_FALSE(camera_on_worm(match));
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("an announced weapon shows its status line, and the worm draws it and takes aim", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    hold_handles(match);
    fill_board(match.state);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    const Worm& worm = match.worm(1, 1);
    CHECK(status_shown(match.state));
    CHECK(state_of(worm) == WormState::AIMING);
    // Drawn from standing (488), then aimed (564).
    CHECK(worm.animation.glyph == 488);
    CHECK(worm.animation.queue[1].glyph == 564);
    CHECK(camera_on_worm(match));
}

TEST_CASE("an announced weapon taken fades the worm's aim display", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    show_all(worm.shown, 0x8000);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    CHECK(worm.shown.aim_fade == EasedValue{.value = 0x8000, .target = 0});
    CHECK(worm.shown.aim_grow == EasedValue{.value = 0x8000, .target = 0});
    CHECK(worm.shown.tag_fade.target == 0x8000);
}

TEST_CASE("a weapon is announced only to an active worm in its turn, when the message asks", "[worm weapons]") {
    const auto announced = [](std::uint32_t has_turn, std::uint32_t active, std::int32_t announce) {
        TestMatch match({1});
        arm(match, AimedType::UZI);
        WormBlock& block = match.worm(1, 1).block;
        block.weapon = 0;
        block.has_turn = has_turn;
        block.active = active;
        fill_board(match.state);
        send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, announce});
        CHECK(block.weapon == HELD);
        return status_shown(match.state) || state_of(match.worm(1, 1)) != WormState::IDLE;
    };
    CHECK(announced(1, 1, 1));
    CHECK_FALSE(announced(0, 1, 1));
    CHECK_FALSE(announced(1, 0, 1));
    CHECK_FALSE(announced(1, 1, 0));
}

TEST_CASE("a walking worm hears of the weapon but does not take aim", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    hold_handles(match);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    fill_board(match.state);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    CHECK(status_shown(match.state));
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK_FALSE(camera_on_worm(match));
}

TEST_CASE("a worm aiming already stands and draws the weapon again", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.animation.glyph == 488);
    CHECK(worm.animation.queue[1].glyph == 564);
}

TEST_CASE("a worm in state IDLE_BLOCKED takes aim as one standing", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::IDLE_BLOCKED);
    send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.animation.glyph == 488);
}

TEST_CASE("an announced weapon readies the aim for aim styles 1 to 3 and most types of style 4", "[worm weapons]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        bool aims;
    };

    std::vector<Case> cases{{AimStyle::AIMED, 1, true},
                            {AimStyle::PLACED, 0, true},
                            {AimStyle::TARGETED, 0, true},
                            {static_cast<AimStyle>(5), 0, false},
                            {static_cast<AimStyle>(-1), 0, false}};

    for (std::int32_t type = 0; type <= 25; ++type) {
        cases.push_back({AimStyle::IN_PLACE, type, type != 0 && type != 7 && type != 12 && type != 25});
    }

    for (const Case& entry : cases) {
        CAPTURE(entry.aim_style, entry.type);
        TestMatch match({1});
        arm(match, entry.aim_style, entry.type, 1);
        hold_handles(match);
        send(match, MessageId::SELECT_WEAPON, {1, 1, HELD_WORD, 1});
        CHECK(state_of(match.worm(1, 1)) == (entry.aims ? WormState::AIMING : WormState::IDLE));
        // The camera turns to the worm either way.
        CHECK(camera_on_worm(match));
    }
}

// ---- message FIRE: the fire key ----

TEST_CASE("the fire key in state PNEUMATIC_DRILL or BLOW_TORCH stands the worm up", "[worm weapons]") {
    for (const WormState state : {WormState::PNEUMATIC_DRILL, WormState::BLOW_TORCH}) {
        CAPTURE(state);
        TestMatch match({1});
        time_sprites(match.state);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        send(match, MessageId::FIRE);
        CHECK(state_of(worm) == WormState::IDLE);
    }
}

TEST_CASE("the fire key of a flung worm matters only while its super weapon flies", "[worm weapons]") {
    struct Flags {
        std::int32_t flag_250;
        std::int32_t flag_258;
        std::int32_t flag_254;
        bool reported;
    };

    for (const Flags& flags :
         {Flags{1, 0, 1, true}, Flags{0, 0, 1, false}, Flags{1, 1, 1, false}, Flags{1, 0, 0, false}}) {
        CAPTURE(flags.flag_250, flags.flag_258, flags.flag_254);
        TestMatch match({1});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::KNOCKED);
        worm.block.rope_used = flags.flag_250;
        worm.block.rope_flying = flags.flag_258;
        worm.block.ropes_left = flags.flag_254;
        send(match, MessageId::FIRE);
        // Flung off the rope, the key throws it again.
        CHECK((worm.block.rope_flying == 1) == (flags.reported || flags.flag_258 == 1));
        CHECK(state_of(worm) == WormState::KNOCKED);
    }
}

TEST_CASE("from logic version 487 the fire key does nothing while the turn's retreat runs", "[worm weapons]") {
    struct Case {
        std::int32_t version;
        std::uint32_t retreat;
        bool fires;
    };

    for (const Case test : {Case{486, 1, true}, Case{487, 0, true}, Case{487, 1, false}}) {
        CAPTURE(test.version, test.retreat);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.manager().turn.retreat_active = test.retreat;
        send(match, MessageId::FIRE);
        CHECK((state_of(match.worm(1, 1)) == WormState::FIRING) == test.fires);
    }
}

TEST_CASE("the fire key in the air does nothing with a weapon aimed from the ground", "[worm weapons]") {
    for (const WormState state :
         {WormState::JUMP_WIND_UP, WormState::JUMPING, WormState::LANDING, WormState::FALLING, WormState::STUCK}) {
        CAPTURE(state);
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        send(match, MessageId::FIRE);
        CHECK(match.state.unported.parts.empty());
        CHECK(match.worm(1, 1).block.shots == 0);
    }
}

TEST_CASE("the fire key on the jet pack, rope, bungee or parachute does nothing with a gun", "[worm weapons]") {
    for (const WormState state :
         {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE}) {
        CAPTURE(state);
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        send(match, MessageId::FIRE);
        CHECK(match.state.unported.parts.empty());
        CHECK(match.worm(1, 1).block.shots == 0);
    }
}

TEST_CASE("the fire key does nothing in the other states", "[worm weapons]") {
    for (const WormState state : {WormState::CHARGING, WormState::FIRING, WormState::RECOIL, WormState::BURST_PAUSE,
                                  WormState::FALLEN, WormState::DEAD}) {
        CAPTURE(state);
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == state);
        CHECK(match.worm(1, 1).block.shots == 0);
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("the fire key fires from standing, walking or aiming", "[worm weapons]") {
    for (const WormState state :
         {WormState::AWAITING_SPAWN, WormState::IDLE, WormState::WALKING, WormState::AIMING, WormState::IDLE_BLOCKED}) {
        CAPTURE(state);
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
        CHECK(match.worm(1, 1).block.shots == 1);
    }
}

// ---- the fire key from standing or aiming ----

TEST_CASE(
    "without a weapon, from an inactive worm or while the shot runs, the fire key only turns the worm "
    "before rules 48",
    "[worm weapons]") {
    struct Pressed {
        std::int32_t facing;
        std::int32_t shots;
    };

    // The right walking key is held; it turns the worm from rules 29.
    const auto press = [](std::int32_t version, auto prepare) {
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.state.settings.logic_version = version;
        WormBlock& block = match.worm(1, 1).block;
        block.facing = -1;
        block.right_held = 1;
        prepare(match);
        send(match, MessageId::FIRE);
        return Pressed{block.facing, block.shots};
    };
    const auto unarmed = [](TestMatch& match) { match.worm(1, 1).block.weapon = 0; };
    const auto inactive = [](TestMatch& match) { match.worm(1, 1).block.active = 0; };
    const auto running = [](TestMatch& match) { match.record(1, 1).turn_running = 1; };
    for (const Pressed pressed : {press(47, unarmed), press(47, inactive), press(47, running)}) {
        CHECK(pressed.facing == 1);
        CHECK(pressed.shots == 0);
    }

    CHECK(press(48, unarmed).facing == -1);
    // Without a walking key there is nothing to turn to.
    const auto unarmed_still = [](TestMatch& match) {
        match.worm(1, 1).block.weapon = 0;
        match.worm(1, 1).block.right_held = 0;
    };
    CHECK(press(47, unarmed_still).facing == -1);
    // Everything in place, the shot starts.
    const Pressed fired = press(47, [](TestMatch&) {});
    CHECK(fired.facing == 1);
    CHECK(fired.shots == 1);
}

TEST_CASE("the walking keys held turn the worm as it fires, from rules 29 unless its facing is locked",
          "[worm weapons]") {
    const auto facing_after = [](std::int32_t version, std::uint32_t left, std::uint32_t right, std::uint32_t locked,
                                 std::int32_t facing) {
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.state.settings.logic_version = version;
        WormBlock& block = match.worm(1, 1).block;
        block.facing = facing;
        block.left_held = left;
        block.right_held = right;
        block.facing_locked = locked;
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
        return block.facing;
    };
    CHECK(facing_after(400, 0, 1, 0, -1) == 1);
    CHECK(facing_after(400, 1, 0, 0, 1) == -1);
    CHECK(facing_after(400, 1, 1, 0, -1) == -1);
    CHECK(facing_after(400, 0, 1, 1, -1) == -1);
    CHECK(facing_after(28, 0, 1, 0, -1) == -1);
    CHECK(facing_after(29, 0, 1, 0, -1) == 1);
}

TEST_CASE("from rules 259 a weapon that aims at a point is refused without a target", "[worm weapons]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t options;
        std::int32_t shot_kind;  // the first shot's flight: 1 aims at a point
        bool needs_target;
    };

    const std::array cases{
        Case{AimStyle::AIMED, 3, 1, true},    Case{AimStyle::AIMED, 3, 0, false},  Case{AimStyle::AIMED, 1, 1, false},
        Case{AimStyle::PLACED, 2, 1, true},   Case{AimStyle::PLACED, 2, 0, false}, Case{AimStyle::PLACED, 1, 1, false},
        Case{AimStyle::TARGETED, 0, 0, true},
    };

    for (const Case& entry : cases) {
        CAPTURE(entry.aim_style, entry.options, entry.shot_kind);
        const auto shots_after = [&](std::int32_t version, std::int32_t target) {
            TestMatch match({1});
            WeaponDef& weapon = arm(match, entry.aim_style, 1, entry.options);
            change_first_shot(weapon, [&](ShotConfig& shot) { shot.flight = static_cast<Flight>(entry.shot_kind); });
            match.state.settings.logic_version = version;
            match.worm(1, 1).block.target_direction = target;
            send(match, MessageId::FIRE);
            return match.worm(1, 1).block.shots;
        };
        CHECK(shots_after(259, 0) == (entry.needs_target ? 0 : 1));
        CHECK(shots_after(259, 1) == 1);
        CHECK(shots_after(258, 0) == 1);
    }
}

TEST_CASE("a weapon of aim style 4 type 7 or 12 is refused, turning the worm only before rules 48", "[worm weapons]") {
    for (const std::int32_t type : {7, 12}) {
        CAPTURE(type);
        const auto facing_after = [&](std::int32_t version, std::uint32_t right) {
            TestMatch match({1});
            arm(match, AimStyle::IN_PLACE, type);
            match.state.settings.logic_version = version;
            WormBlock& block = match.worm(1, 1).block;
            block.facing = -1;
            block.right_held = right;
            send(match, MessageId::FIRE);
            CHECK(block.shots == 0);
            CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
            return block.facing;
        };
        CHECK(facing_after(47, 1) == 1);
        CHECK(facing_after(48, 1) == -1);
        CHECK(facing_after(47, 0) == -1);
    }
}

TEST_CASE("the ninja rope shoots out at once, without a shot of the turn", "[worm weapons]") {
    TestMatch match({1});
    arm(match, InPlaceType::NINJA_ROPE);
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.facing = -1;
    block.right_held = 1;
    block.weapon_power = Fixed::from_raw(0x5000);
    block.burst_shots = 3;
    block.burst_length = 4;
    TurnSync& sync = match.state.transient.sync;
    sync.snapshot_taken = 1;
    send(match, MessageId::FIRE);
    CHECK(state_of(worm) == WormState::SHOOTING_ROPE);
    CHECK(block.rope_flying == 1);
    CHECK(block.facing == 1);
    CHECK(block.weapon_power.raw() == 0);
    CHECK(block.burst_shots == 1);
    CHECK(block.burst_length == 1);
    CHECK(block.shots == 0);
    // The sync point takes the turn's snapshot.
    CHECK(sync.ready == 1u);
    CHECK(sync.snapshot_taken == 0u);
}

TEST_CASE("the rope's shot keeps the facing without a walking key, and asks no snapshot of a replay",
          "[worm weapons]") {
    TestMatch match({1});
    arm(match, InPlaceType::NINJA_ROPE);
    WormBlock& block = match.worm(1, 1).block;
    block.facing = -1;
    TurnSync& sync = match.state.transient.sync;
    sync.replaying = 1;
    sync.snapshot_taken = 1;
    send(match, MessageId::FIRE);
    CHECK(state_of(match.worm(1, 1)) == WormState::SHOOTING_ROPE);
    CHECK(block.facing == -1);
    CHECK(sync.ready == 0u);
    CHECK(sync.snapshot_taken == 1u);
}

TEST_CASE("the fire key places a girder where it fits", "[worm weapons]") {
    struct Case {
        std::int32_t version;
        std::int32_t handle;
        bool image;
        bool fires;
    };

    // From rules 33 a girder without a handle needs no place, below rules -1
    // any place does; otherwise its picture must fit.
    for (const Case& test : {Case{47, 0, false, true}, Case{32, 0, false, false}, Case{-2, 1, false, true},
                             Case{47, 1, true, true}, Case{47, 1, false, false}}) {
        CAPTURE(test.version, test.handle, test.image);
        TestMatch match({1});
        arm(match, InPlaceType::GIRDER);
        match.state.settings.logic_version = test.version;
        match.state.setup.map_width = 200;
        match.state.setup.map_height = 200;
        match.state.landscape.mask.width = 200;

        if (test.image) {
            CollisionMask pixel;
            pixel.width = 1;
            pixel.height = 1;
            pixel.stride = 4;
            pixel.rows = {1, 0, 0, 0};
            match.state.setup.target_images[1] = pixel;
        }

        WormBlock& block = match.worm(1, 1).block;
        block.target_handle = test.handle;
        block.target_x = 100 << 16;
        block.target_y = 100 << 16;
        block.facing = -1;
        block.right_held = 1;
        send(match, MessageId::FIRE);
        CHECK(block.shots == (test.fires ? 1 : 0));
        CHECK(state_of(match.worm(1, 1)) == (test.fires ? WormState::FIRING : WormState::IDLE));
        // From rules 29 the walking key held turns the worm; refused below
        // rules 48 too.
        CHECK(block.facing == (test.version >= 29 ? 1 : -1));
    }
}

TEST_CASE("the Teleport fires at a target the worm fits at, the target moved to its pixel", "[worm weapons]") {
    TestMatch match({1});
    arm(match, InPlaceType::TELEPORT);
    WormBlock& block = match.worm(1, 1).block;
    block.target_direction = 1;
    block.target_x = Fixed::from_raw(0x12C8000).raw();  // 300.5
    block.target_y = Fixed::from_raw(0xC88000).raw();   // 200.5
    send(match, MessageId::FIRE);
    CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
    CHECK(block.shots == 1);
    CHECK(block.target_x == Fixed::from_int(300).raw());
    CHECK(block.target_y == Fixed::from_int(200).raw());
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Teleport is refused where the worm does not fit, and from rules 259 without a direction",
          "[worm weapons]") {
    struct Case {
        std::int32_t version;
        std::int32_t target_y;  // pixels; the lowest place a worm may be put is 1000
        std::int32_t direction;
        bool fires;
        std::int32_t facing;  // the walking keys turn a worm that fires, and one refused before rules 48
    };

    for (const Case test : {Case{47, 1000, 1, false, 1}, Case{259, 999, 0, false, -1}, Case{258, 999, 0, true, 1},
                            Case{-2, 1000, 0, true, -1}}) {
        CAPTURE(test.version, test.target_y, test.direction);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        arm(match, InPlaceType::TELEPORT);
        WormBlock& block = match.worm(1, 1).block;
        block.target_direction = test.direction;
        block.target_x = Fixed::from_int(300).raw();
        block.target_y = Fixed::from_int(test.target_y).raw();
        block.facing = -1;
        block.right_held = 1;
        send(match, MessageId::FIRE);
        CHECK((state_of(match.worm(1, 1)) == WormState::FIRING) == test.fires);
        CHECK(block.shots == (test.fires ? 1 : 0));
        CHECK(block.target_y == Fixed::from_int(test.target_y).raw());
        CHECK(block.facing == test.facing);
    }
}

TEST_CASE("a worm waiting to be placed fires the Teleport as a later shot from rules 448", "[worm weapons]") {
    struct Case {
        std::int32_t version;
        WormState state;
        WormState fires_as;
    };

    for (const Case test : {Case{447, WormState::AWAITING_SPAWN, WormState::FIRING},
                            Case{448, WormState::AWAITING_SPAWN, WormState::FIRING_AGAIN},
                            Case{448, WormState::IDLE, WormState::FIRING}}) {
        CAPTURE(test.version, test.state);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        arm(match, InPlaceType::TELEPORT);
        Worm& worm = match.worm(1, 1);
        worm.block.target_direction = 1;
        worm.block.target_x = Fixed::from_int(300).raw();
        worm.block.target_y = Fixed::from_int(200).raw();
        worm.entity.block.state = std::to_underlying(test.state);
        send(match, MessageId::FIRE);
        CHECK(state_of(worm) == test.fires_as);
    }
}

TEST_CASE("a worm not aiming takes aim before it fires, except one awaiting placement from rules 448",
          "[worm weapons]") {
    // Taking aim keeps the aim in steps of 512.
    const auto aim_after = [](WormState state, std::int32_t version) {
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.state.settings.logic_version = version;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.aim_angle = 0x8123;
        send(match, MessageId::FIRE);
        CHECK(state_of(worm) == WormState::FIRING);
        return worm.block.aim_angle;
    };
    CHECK(aim_after(WormState::IDLE, 400) == 0x8000);
    CHECK(aim_after(WormState::AIMING, 400) == 0x8123);
    CHECK(aim_after(WormState::AWAITING_SPAWN, 447) == 0x8000);
    CHECK(aim_after(WormState::AWAITING_SPAWN, 448) == 0x8123);
}

TEST_CASE("the fire key starts the shot afresh and readies the turn's snapshot", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon_power = Fixed::from_raw(0x5000);
    block.burst_shots = 3;
    block.burst_length = 4;
    TurnSync& sync = match.state.transient.sync;
    sync.snapshot_taken = 1;
    send(match, MessageId::FIRE);
    CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
    CHECK(block.shots == 1);
    CHECK(block.weapon_power.raw() == 0);
    CHECK(block.burst_shots == 1);
    CHECK(block.burst_length == 1);
    CHECK(sync.ready == 1u);
    CHECK(sync.snapshot_taken == 0u);
    // Nothing draws: no voice for a weapon that fires at once.
    CHECK(match.state.data.random.match_random == 0u);
}

TEST_CASE("a replay's shot asks for no snapshot", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
    TurnSync& sync = match.state.transient.sync;
    sync.replaying = 1;
    sync.snapshot_taken = 1;
    send(match, MessageId::FIRE);
    CHECK(match.worm(1, 1).block.shots == 1);
    CHECK(sync.ready == 0u);
    CHECK(sync.snapshot_taken == 1u);
}

TEST_CASE("a weapon of aim style 1 with options 1 or 2 fires a burst of its parameter's shots", "[worm weapons]") {
    for (const std::int32_t options : {1, 2}) {
        CAPTURE(options);
        TestMatch match({1});
        WeaponDef& weapon = arm(match, AimStyle::AIMED, 1, options);
        weapon.parameter = 3;
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
        CHECK(match.worm(1, 1).block.burst_length == 3);
    }
}

TEST_CASE("a charged weapon picks the worm's voice and fires at once at a fixed power, or charges", "[worm weapons]") {
    TestMatch fixed({1});
    WeaponDef& weapon = arm(fixed, AimedType::UZI, FiringMode::CHARGED);
    set_fixed_power(weapon, 33);
    send(fixed, MessageId::FIRE);
    CHECK(state_of(fixed.worm(1, 1)) == WormState::FIRING);
    // (33 << 16) / 100.
    CHECK(fixed.worm(1, 1).block.weapon_power.raw() == 21626);
    CHECK(fixed.state.data.random.match_random == after_draws(1));

    TestMatch charged({1});
    arm(charged, AimedType::UZI, FiringMode::CHARGED);
    charged.worm(1, 1).block.weapon_retracting = 1;
    send(charged, MessageId::FIRE);
    CHECK(state_of(charged.worm(1, 1)) == WormState::CHARGING);
    CHECK(charged.worm(1, 1).block.weapon_power.raw() == 0);
    CHECK(charged.worm(1, 1).block.weapon_retracting == 0);
    CHECK(charged.state.data.random.match_random == after_draws(1));
}

TEST_CASE("a weapon of aim style 1 with options 4 fires at once; with other options it only takes aim",
          "[worm weapons]") {
    for (const std::int32_t options : {4, 0, 5}) {
        CAPTURE(options);
        TestMatch match({1});
        arm(match, AimStyle::AIMED, 1, options);
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == (options == 4 ? WormState::FIRING : WormState::AIMING));
        CHECK(match.worm(1, 1).block.shots == 1);
    }
}

TEST_CASE("a weapon of aim style 2 fires the count as its burst, at a twentieth of full power or its own",
          "[worm weapons]") {
    struct Case {
        std::int32_t type;
        std::int32_t options;
        WormState state;
        std::int32_t burst_length;
        std::int32_t power;
    };

    // Options 1 and 3 fire at 3276, options 2 at the percentage after its
    // parameter: 75 here.
    const std::array cases{
        Case{1, 1, WormState::FIRING, 3, 3276}, Case{0, 1, WormState::FIRING, 1, 3276},
        Case{1, 3, WormState::FIRING, 3, 3276}, Case{1, 2, WormState::FIRING, 3, 49152},
        Case{1, 0, WormState::AIMING, 3, 0},
    };

    for (const Case& entry : cases) {
        CAPTURE(entry.type, entry.options);
        TestMatch match({1});
        WeaponDef& weapon = arm(match, AimStyle::PLACED, entry.type, entry.options);
        set_fixed_power(weapon, 75);
        match.worm(1, 1).block.count_setting = 3;
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == entry.state);
        CHECK(match.worm(1, 1).block.burst_length == entry.burst_length);
        CHECK(match.worm(1, 1).block.weapon_power.raw() == entry.power);
    }
}

TEST_CASE("a thrown weapon with a target is thrown, the worm's voice picked", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::TARGETED);
    match.worm(1, 1).block.target_direction = 1;
    send(match, MessageId::FIRE);
    CHECK(state_of(match.worm(1, 1)) == WormState::FIRING);
    CHECK(match.worm(1, 1).block.shots == 1);
    CHECK(match.state.data.random.match_random == after_draws(1));
}

TEST_CASE("weapons of aim style 4 are used at once, except types 0 and 25, which only take aim", "[worm weapons]") {
    for (const std::int32_t type : {1, 2, 3, 4, 5, 8, 9, 11, 13, 14, 15, 16, 18, 19, 20, 21, 22, 23, 24, 0, 25}) {
        CAPTURE(type);
        TestMatch match({1});
        arm(match, AimStyle::IN_PLACE, type);
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == (type == 0 || type == 25 ? WormState::AIMING : WormState::FIRING));
        CHECK(match.worm(1, 1).block.shots == 1);
    }
}

TEST_CASE("a weapon of another aim style only takes aim", "[worm weapons]") {
    for (const AimStyle aim_style : {AimStyle::NONE, static_cast<AimStyle>(5)}) {
        CAPTURE(aim_style);
        TestMatch match({1});
        arm(match, aim_style);
        send(match, MessageId::FIRE);
        CHECK(state_of(match.worm(1, 1)) == WormState::AIMING);
        CHECK(match.worm(1, 1).block.shots == 1);
    }
}

// ---- message FIRE_RELEASED: the fire key's release ----

TEST_CASE("letting go of the fire key fires a charging weapon of aim style 1", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI, FiringMode::CHARGED);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::CHARGING);
    send(match, MessageId::FIRE_RELEASED);
    CHECK(state_of(worm) == WormState::FIRING);
}

TEST_CASE("letting go of the fire key needs a charging weapon of aim style 1 in an active worm's hand",
          "[worm weapons]") {
    const auto released = [](auto prepare) {
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::CHARGED);
        match.worm(1, 1).entity.block.state = std::to_underlying(WormState::CHARGING);
        prepare(match);
        send(match, MessageId::FIRE_RELEASED);
        return state_of(match.worm(1, 1));
    };
    CHECK(released([](TestMatch& match) { match.worm(1, 1).block.weapon = 0; }) == WormState::CHARGING);
    CHECK(released([](TestMatch& match) { match.worm(1, 1).block.active = 0; }) == WormState::CHARGING);
    CHECK(released([](TestMatch& match) { match.state.setup.weapons[HELD].aim_style = AimStyle::PLACED; }) ==
          WormState::CHARGING);
    CHECK(released([](TestMatch& match) {
              match.worm(1, 1).entity.block.state = std::to_underlying(WormState::AIMING);
          }) == WormState::AIMING);
}

// ---- the aim ----

namespace {

// The first worm aiming weapon `held` at `angle`, facing right.
Worm& aiming_with(TestMatch& match, AimStyle aim_style, std::int32_t type, std::int32_t angle) {
    arm(match, aim_style, type);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::AIMING);
    worm.block.facing_right = 1;
    worm.block.aim_angle = angle;
    return worm;
}

void turn_aim(TestMatch& match) { run(match, aim); }

}  // namespace

TEST_CASE("the aim turns only for an active worm with a weapon in hand", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x8000);
    worm.block.up_held = 1;
    worm.block.active = 0;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x8000);
    worm.block.active = 1;
    worm.block.weapon = 0;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x8000);
}

TEST_CASE("the keys turn the aim by 512, the up key lowering its number while the worm faces right", "[worm weapons]") {
    struct Keys {
        std::uint8_t facing_right;
        std::uint32_t up;
        std::uint32_t down;
        std::int32_t expected;
    };

    const std::array cases{
        Keys{1, 1, 0, 0x7E00}, Keys{1, 0, 1, 0x8200}, Keys{0, 1, 0, 0x8200},
        Keys{0, 0, 1, 0x7E00}, Keys{1, 1, 1, 0x8000}, Keys{0, 0, 0, 0x8000},
    };

    for (const Keys& keys : cases) {
        CAPTURE(keys.facing_right, keys.up, keys.down);
        TestMatch match({1});
        Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x8000);
        worm.block.facing_right = keys.facing_right;
        worm.block.up_held = keys.up;
        worm.block.down_held = keys.down;
        turn_aim(match);
        CHECK(worm.block.aim_angle == keys.expected);
        // Aiming already, it does not take aim again: no sprite starts.
        CHECK(state_of(worm) == WormState::AIMING);
        CHECK(worm.animation.glyph == 0);
    }
}

TEST_CASE("turning the aim takes aim first, unless the turn's shot runs", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x8000);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.up_held = 1;
    turn_aim(match);
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.block.aim_angle == 0x7E00);

    TestMatch running({1});
    Worm& shooting = aiming_with(running, AimStyle::AIMED, 1, 0x8000);
    shooting.entity.block.state = std::to_underlying(WormState::IDLE);
    shooting.block.up_held = 1;
    running.record(1, 1).turn_running = 1;
    turn_aim(running);
    CHECK(state_of(shooting) == WormState::IDLE);
    CHECK(shooting.block.aim_angle == 0x7E00);
}

TEST_CASE("the aim of a weapon of aim style 1 type 10 stays between a quarter and three quarters", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::AIMED, 10, 0x4000);
    WormBlock& block = worm.block;
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0x4000);
    block.up_held = 0;
    block.down_held = 1;
    block.aim_angle = 0xC000;
    turn_aim(match);
    CHECK(block.aim_angle == 0xC000);
    // Another type of the style turns past.
    match.state.setup.weapons[HELD].type = 9;
    turn_aim(match);
    CHECK(block.aim_angle == 0xC200);
}

TEST_CASE("weapons of aim styles 0 and 3 do not aim", "[worm weapons]") {
    for (const AimStyle aim_style : {AimStyle::NONE, AimStyle::TARGETED}) {
        CAPTURE(aim_style);
        TestMatch match({1});
        Worm& worm = aiming_with(match, aim_style, 0, 0x8123);
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
        worm.block.up_held = 1;
        turn_aim(match);
        CHECK(worm.block.aim_angle == 0x8123);
        CHECK(state_of(worm) == WormState::IDLE);
    }
}

TEST_CASE("a weapon of aim style 2 only takes aim", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::PLACED, 1, 0x8000);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.up_held = 1;
    turn_aim(match);
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.block.aim_angle == 0x8000);
    // Aiming, the keys do nothing at all.
    worm.block.aim_angle = 0x8123;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x8123);
}

TEST_CASE("the aim of a weapon of aim style 4 type 2 stays between a half and 0xD999, in steps of 512",
          "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 2, 0x8000);
    WormBlock& block = worm.block;
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    block.up_held = 0;
    block.down_held = 1;
    block.aim_angle = 0xD800;
    turn_aim(match);
    // 0xDA00 is held to 0xD999, which the steps of 512 bring to 0xD800.
    CHECK(block.aim_angle == 0xD800);
    block.aim_angle = 0xA000;
    turn_aim(match);
    CHECK(block.aim_angle == 0xA200);
}

TEST_CASE("a weapon of aim style 4 type 4 turns a quarter at a time, then waits 16 frames", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 4, 0x8000);
    WormBlock& block = worm.block;
    // Facing right the up key turns down, on the up key's timer.
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0x4000);
    CHECK(block.aim_up_cooldown == 16u);
    turn_aim(match);
    CHECK(block.aim_angle == 0x4000);
    // The down key turns up, on the down key's timer; with the other key
    // waiting it turns even with both held.
    block.down_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    CHECK(block.aim_down_cooldown == 16u);
    // Both waiting, nothing turns.
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    // Facing left the keys and their cooldowns swap.
    block.facing_right = 0;
    block.up_held = 0;
    block.aim_down_cooldown = 0;
    turn_aim(match);
    CHECK(block.aim_angle == 0x4000);
    CHECK(block.aim_down_cooldown == 16u);
}

TEST_CASE("a weapon of aim style 4 type 4 keeps its aim at the nearest quarter", "[worm weapons]") {
    for (const auto& [angle, expected] : {std::pair{0x5000, 0x4000}, std::pair{0x6000, 0x8000}, std::pair{0x1FFF, 0}}) {
        CAPTURE(angle);
        TestMatch match({1});
        const Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 4, angle);
        turn_aim(match);
        CHECK(worm.block.aim_angle == expected);
    }
}

TEST_CASE("a weapon of aim style 4 type 6 keeps its aim within the rope's swing", "[worm weapons]") {
    // The ninja rope's options, third byte: 0 from 13107 up (12800 in steps
    // of 512), 1 from a half up, any other from three quarters up.
    for (const auto& [swing, expected] :
         {std::pair{0, 12800}, std::pair{1, 0x8000}, std::pair{2, 0xC000}, std::pair{-1, 0xC000}}) {
        CAPTURE(swing);
        TestMatch match({1});
        const Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 6, 0x1000);
        weapon_def(match.state.setup, Weapon::NINJA_ROPE).options =
            Fixed::from_int(static_cast<std::uint8_t>(swing)).raw();
        turn_aim(match);
        CHECK(worm.block.aim_angle == expected);
    }

    // Never past straight up; the keys turn the aim first.
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 6, 0x10200);
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x10000);
    worm.block.up_held = 1;
    worm.block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x7E00);
}

TEST_CASE("before rules 56 a weapon of aim style 4 type 11 points six ways, the second to the fourth",
          "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = 55;
    Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 11, 0x8000);
    WormBlock& block = worm.block;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    // Down by 10922 to the second of six, 21845, in steps of 512.
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 21504);
    CHECK(block.aim_up_cooldown == 16u);
    // No lower.
    block.aim_up_cooldown = 0;
    turn_aim(match);
    CHECK(block.aim_angle == 21504);
    // While the key waits it does not turn.
    block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    // Up by 13107 to the fourth, 43690, in steps of 512; no higher.
    block.up_held = 0;
    block.down_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 43520);
    CHECK(block.aim_down_cooldown == 16u);
    block.aim_down_cooldown = 0;
    turn_aim(match);
    CHECK(block.aim_angle == 43520);
    block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
}

TEST_CASE("from rules 56 a weapon of aim style 4 type 11 points eight ways, the third to the fifth", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = 56;
    Worm& worm = aiming_with(match, AimStyle::IN_PLACE, 11, 0x8000);
    WormBlock& block = worm.block;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0x6000);
    CHECK(block.aim_up_cooldown == 16u);
    block.aim_up_cooldown = 0;
    turn_aim(match);
    CHECK(block.aim_angle == 0x6000);
    block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    block.up_held = 0;
    block.down_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0xA000);
    CHECK(block.aim_down_cooldown == 16u);
    block.aim_down_cooldown = 0;
    turn_aim(match);
    CHECK(block.aim_angle == 0xA000);
    block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
}

TEST_CASE("weapons of aim style 4 that are used as they are do not aim", "[worm weapons]") {
    for (const std::int32_t type : {1, 3, 5, 7, 8, 9, 10, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24}) {
        CAPTURE(type);
        TestMatch match({1});
        Worm& worm = aiming_with(match, AimStyle::IN_PLACE, type, 0x8123);
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
        worm.block.up_held = 1;
        turn_aim(match);
        CHECK(worm.block.aim_angle == 0x8123);
        CHECK(state_of(worm) == WormState::IDLE);
    }
}

TEST_CASE("a weapon of an aim style or type that does not turn only has its aim kept in steps of 512",
          "[worm weapons]") {
    for (const auto& [aim_style, type] : {std::pair{AimStyle::IN_PLACE, 0}, std::pair{AimStyle::IN_PLACE, 25},
                                          std::pair{static_cast<AimStyle>(5), 0}}) {
        CAPTURE(aim_style, type);
        TestMatch match({1});
        Worm& worm = aiming_with(match, aim_style, type, 0x8123);
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
        worm.block.up_held = 1;
        turn_aim(match);
        CHECK(worm.block.aim_angle == 0x8000);
        CHECK(state_of(worm) == WormState::IDLE);
    }
}

TEST_CASE("the aim stays between straight down and straight up, in steps of 512", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x100);
    WormBlock& block = worm.block;
    block.up_held = 1;
    turn_aim(match);
    CHECK(block.aim_angle == 0);
    block.up_held = 0;
    block.down_held = 1;
    block.aim_angle = 0x10000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x10000);
    block.down_held = 0;
    block.aim_angle = 0x8123;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8000);
    // The worm faces as it did.
    CHECK(block.facing == 1);
    CHECK(block.facing_right == 1);
}

TEST_CASE("with the scheme's aim wrap an aim turned past straight down or up turns the worm round", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.aim_wraps = true;
    Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x100);
    WormBlock& block = worm.block;
    block.shown_aim_angle = 0x300;
    block.up_held = 1;
    turn_aim(match);
    // 0x100 - 0x200 is -0x100, -0x200 in steps of 512, turned round to 0x200.
    CHECK(block.aim_angle == 0x200);
    CHECK(block.shown_aim_angle == -0x300);
    CHECK(block.facing_right == 0);
    CHECK(block.facing == -1);
    // Past straight up: 0x10200 turns round to 0xFE00.
    block.facing_right = 1;
    block.facing = 1;
    block.shown_aim_angle = 0x400;
    block.up_held = 0;
    block.down_held = 1;
    block.aim_angle = 0x10000;
    turn_aim(match);
    CHECK(block.aim_angle == 0xFE00);
    CHECK(block.shown_aim_angle == 0x1FC00);
    CHECK(block.facing_right == 0);
    CHECK(block.facing == -1);
    // Within the range nothing turns round.
    block.facing_right = 1;
    block.facing = 1;
    block.aim_angle = 0x8000;
    turn_aim(match);
    CHECK(block.aim_angle == 0x8200);
    CHECK(block.facing_right == 1);
    CHECK(block.facing == 1);
}

TEST_CASE("weapon 3's aim stops short of straight up", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = aiming_with(match, AimStyle::AIMED, 1, 0x10000);
    match.state.setup.weapons[3] = match.state.setup.weapons[HELD];
    worm.block.weapon = 3;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0xFC00);
    // Another weapon reaches straight up.
    worm.block.weapon = HELD;
    worm.block.aim_angle = 0x10000;
    turn_aim(match);
    CHECK(worm.block.aim_angle == 0x10000);
}

// ---- the aim display ----

namespace {

// The first worm showing weapon `held` (aim style 1 type 1, sprite 564),
// aimed at `angle`, its sprite standing still at `value`.
Worm& showing(TestMatch& match, std::int32_t angle, std::int32_t value) {
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.block.aim_shown = 1;
    worm.block.aim_angle = angle;
    worm.animation.glyph = 564;
    worm.animation.value = value;
    return worm;
}

void ease(TestMatch& match) { ease_aim(match.worm(1, 1), match.state); }

}  // namespace

TEST_CASE("the shown aim eases only while the worm shows a weapon's aim", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = showing(match, 0x8000, 0x4000);
    WormBlock& block = worm.block;
    block.aim_ease_ramp = 0x1234;
    block.shown_aim_angle = 0x2345;
    block.aim_shown = 0;
    ease(match);
    CHECK(block.aim_ease_ramp == 0x1234);
    CHECK(block.shown_aim_angle == 0x2345);
    CHECK(worm.animation.value == 0x4000);
    block.aim_shown = 1;
    block.weapon = 0;
    ease(match);
    CHECK(block.aim_ease_ramp == 0x1234);
    CHECK(block.shown_aim_angle == 0x2345);
    CHECK(worm.animation.value == 0x4000);
}

TEST_CASE("the ramp and the shown aim ease a fifth of the way each frame", "[worm weapons]") {
    TestMatch match({1});
    const Worm& worm = showing(match, 0x8000, 0x8000);
    ease(match);
    // 0 * 0.8 + 0.2, and 0 * 0.8 + 0x8000 * 0.2, in 16.16.
    CHECK(worm.block.aim_ease_ramp == 0x3333);
    CHECK(worm.block.shown_aim_angle == 6553);
    ease(match);
    CHECK(worm.block.aim_ease_ramp == 23592);
    CHECK(worm.block.shown_aim_angle == 11795);
}

TEST_CASE("the weapon's sprite takes an aim less than 364 away at once", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = showing(match, 0x8000, 0x8000 - 363);
    ease(match);
    CHECK(worm.animation.value == 0x8000);
    worm.animation.value = 0x8000 + 363;
    ease(match);
    CHECK(worm.animation.value == 0x8000);
}

TEST_CASE("the weapon's sprite moves three tenths of the way to an aim further off", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = showing(match, 0x8000, 0x4000);
    ease(match);
    // 0x8000 * 0x4CCC + 0x4000 * 0xB333, in 16.16.
    CHECK(worm.animation.value == 21298);
    worm.animation.value = 0x8000 - 364;
    ease(match);
    CHECK(worm.animation.value == 32512);
}

TEST_CASE("the sprite is left alone when it shows the aim already or is not the weapon's", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = showing(match, 0x8000, 0x8000);
    ease(match);
    CHECK(worm.animation.value == 0x8000);
    worm.animation.glyph = 567;
    worm.animation.value = 0x4000;
    ease(match);
    CHECK(worm.animation.value == 0x4000);
    // The shown aim eases all the same.
    CHECK(worm.block.aim_ease_ramp == 23592);
}

TEST_CASE("weapon 18's sprite does not follow the aim", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = showing(match, 0x8000, 0x4000);
    match.state.setup.weapons[18] = match.state.setup.weapons[HELD];
    worm.block.weapon = 18;
    ease(match);
    CHECK(worm.animation.value == 0x4000);
    CHECK(worm.block.aim_ease_ramp == 0x3333);
}

// ---- taking aim (state AIMING) ----

namespace {

void take_aim_from(TestMatch& match, WormState previous) { enter_aiming(match.worm(1, 1), previous, match.state); }

// The aim after the worm takes aim with weapon `held` from `previous`.
std::int32_t aim_after_drawing(AimStyle aim_style, std::int32_t type, WormState previous, std::int32_t angle) {
    TestMatch match({1});
    arm(match, aim_style, type);
    match.worm(1, 1).block.aim_angle = angle;
    take_aim_from(match, previous);
    return match.worm(1, 1).block.aim_angle;
}

struct GlyphCase {
    AimStyle aim_style;
    std::int32_t type;
    std::int32_t options;
    std::int32_t shot_sprite;  // its first shot's sprite
    std::int32_t glyph;
};

struct DrawCase {
    AimStyle aim_style;
    std::int32_t type;
    std::int32_t shot_sprite;
    std::int32_t glyph;
    std::int32_t drawing;
};

}  // namespace

TEST_CASE("between a burst's shots taking aim only clears the charge", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.block.weapon_power = Fixed::from_raw(0x5000);
    worm.block.aim_angle = 0x8123;
    worm.block.aim_ease_ramp = 0x1000;
    worm.animation.glyph = 567;
    take_aim_from(match, WormState::BURST_PAUSE);
    CHECK(worm.block.weapon_power.raw() == 0);
    CHECK(worm.animation.glyph == 567);
    CHECK(worm.block.aim_angle == 0x8123);
    CHECK(worm.block.aim_ease_ramp == 0x1000);
}

TEST_CASE("taking aim without a weapon is reported", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = match.worm(1, 1);
    worm.block.weapon_power = Fixed::from_raw(0x5000);
    worm.animation.glyph = 567;
    take_aim_from(match, WormState::IDLE);
    CHECK(noted(match.state, "a worm taking aim without a weapon"));
    CHECK(worm.block.weapon_power.raw() == 0);
    // Its animation stopped.
    CHECK(worm.animation.glyph == 0);
}

TEST_CASE("each weapon shows its aim with a sprite of its own, tilted with the aim for some", "[worm weapons]") {
    // The game's table; 0 for a weapon without a sprite.
    const std::array cases{
        GlyphCase{AimStyle::AIMED, 1, 0, 0, 564},     GlyphCase{AimStyle::AIMED, 2, 0, 50, 576},
        GlyphCase{AimStyle::AIMED, 2, 0, 51, 582},    GlyphCase{AimStyle::AIMED, 2, 0, 53, 579},
        GlyphCase{AimStyle::AIMED, 2, 0, 55, 585},    GlyphCase{AimStyle::AIMED, 2, 0, 56, 588},
        GlyphCase{AimStyle::AIMED, 2, 0, 52, 0},      GlyphCase{AimStyle::AIMED, 2, 0, 0x10032, 0},
        GlyphCase{AimStyle::AIMED, 3, 0, 0, 525},     GlyphCase{AimStyle::AIMED, 4, 0, 0, 570},
        GlyphCase{AimStyle::AIMED, 5, 0, 0, 543},     GlyphCase{AimStyle::AIMED, 6, 0, 0, 558},
        GlyphCase{AimStyle::AIMED, 7, 0, 0, 531},     GlyphCase{AimStyle::AIMED, 8, 0, 0, 534},
        GlyphCase{AimStyle::AIMED, 9, 0, 0, 528},     GlyphCase{AimStyle::AIMED, 10, 0, 0, 516},
        GlyphCase{AimStyle::AIMED, 11, 0, 0, 685},    GlyphCase{AimStyle::AIMED, 12, 0, 0, 688},
        GlyphCase{AimStyle::AIMED, 0, 0, 0, 0},       GlyphCase{AimStyle::AIMED, 13, 0, 0, 0},
        GlyphCase{AimStyle::PLACED, 0, 1, 0, 388},    GlyphCase{AimStyle::PLACED, 0, 2, 74, 337},
        GlyphCase{AimStyle::PLACED, 0, 2, 78, 334},   GlyphCase{AimStyle::PLACED, 0, 2, 153, 343},
        GlyphCase{AimStyle::PLACED, 0, 2, 162, 346},  GlyphCase{AimStyle::PLACED, 0, 2, 163, 355},
        GlyphCase{AimStyle::PLACED, 0, 2, 164, 340},  GlyphCase{AimStyle::PLACED, 0, 2, 166, 352},
        GlyphCase{AimStyle::PLACED, 0, 2, 173, 349},  GlyphCase{AimStyle::PLACED, 0, 2, 0x1004A, 337},
        GlyphCase{AimStyle::PLACED, 0, 2, 75, 0},     GlyphCase{AimStyle::PLACED, 0, 3, 74, 0},
        GlyphCase{AimStyle::PLACED, 0, 0, 0, 0},      GlyphCase{AimStyle::TARGETED, 0, 0, 0, 412},
        GlyphCase{AimStyle::IN_PLACE, 1, 0, 0, 409},  GlyphCase{AimStyle::IN_PLACE, 3, 0, 0, 409},
        GlyphCase{AimStyle::IN_PLACE, 4, 0, 0, 409},  GlyphCase{AimStyle::IN_PLACE, 2, 0, 0, 519},
        GlyphCase{AimStyle::IN_PLACE, 5, 0, 0, 328},  GlyphCase{AimStyle::IN_PLACE, 19, 0, 0, 328},
        GlyphCase{AimStyle::IN_PLACE, 21, 0, 0, 328}, GlyphCase{AimStyle::IN_PLACE, 22, 0, 0, 328},
        GlyphCase{AimStyle::IN_PLACE, 23, 0, 0, 328}, GlyphCase{AimStyle::IN_PLACE, 24, 0, 0, 328},
        GlyphCase{AimStyle::IN_PLACE, 6, 0, 0, 537},  GlyphCase{AimStyle::IN_PLACE, 8, 0, 0, 358},
        GlyphCase{AimStyle::IN_PLACE, 9, 0, 0, 362},  GlyphCase{AimStyle::IN_PLACE, 10, 0, 0, 418},
        GlyphCase{AimStyle::IN_PLACE, 11, 0, 0, 143}, GlyphCase{AimStyle::IN_PLACE, 13, 0, 0, 242},
        GlyphCase{AimStyle::IN_PLACE, 14, 0, 0, 263}, GlyphCase{AimStyle::IN_PLACE, 15, 0, 0, 266},
        GlyphCase{AimStyle::IN_PLACE, 16, 0, 0, 310}, GlyphCase{AimStyle::IN_PLACE, 17, 0, 0, 307},
        GlyphCase{AimStyle::IN_PLACE, 18, 0, 0, 397}, GlyphCase{AimStyle::IN_PLACE, 20, 0, 0, 469},
        GlyphCase{AimStyle::IN_PLACE, 7, 0, 0, 0},    GlyphCase{AimStyle::IN_PLACE, 12, 0, 0, 0},
        GlyphCase{AimStyle::IN_PLACE, 0, 0, 0, 0},    GlyphCase{AimStyle::IN_PLACE, 25, 0, 0, 0},
        GlyphCase{AimStyle::NONE, 0, 0, 0, 0},        GlyphCase{static_cast<AimStyle>(5), 1, 0, 0, 0},
    };

    for (const GlyphCase& entry : cases) {
        CAPTURE(entry.aim_style, entry.type, entry.options, entry.shot_sprite);
        TestMatch match({1});
        WeaponDef& weapon = arm(match, entry.aim_style, entry.type, entry.options);
        change_first_shot(weapon, [&](ShotConfig& shot) { shot.sprite = entry.shot_sprite; });
        Worm& worm = match.worm(1, 1);
        worm.block.aim_angle = 0x8000;
        take_aim_from(match, WormState::WALKING);
        CHECK(worm.animation.glyph == entry.glyph);
        CHECK(noted(match.state, "a body animation sprite without timing") == (entry.glyph == 0));
        // Aim style 1 and types 2, 6 and 11 of style 4 tilt the sprite with the
        // aim (aim_shown is 1), starting it level; type 4 of style 4 shows
        // four directions (2).
        const bool tilted =
            entry.aim_style == AimStyle::AIMED ||
            (entry.aim_style == AimStyle::IN_PLACE && (entry.type == 2 || entry.type == 6 || entry.type == 11));
        const bool quartered = entry.aim_style == AimStyle::IN_PLACE && entry.type == 4;
        CHECK(worm.block.aim_shown == (tilted ? 1u : quartered ? 2u : 0u));
        CHECK(worm.animation.value == (tilted && entry.glyph != 0 ? 0x8000 : 0));
    }
}

TEST_CASE("a worm taking aim from standing first plays the weapon's drawing animation", "[worm weapons]") {
    const std::array cases{
        DrawCase{AimStyle::IN_PLACE, 11, 0, 143, 304}, DrawCase{AimStyle::IN_PLACE, 13, 0, 242, 448},
        DrawCase{AimStyle::IN_PLACE, 14, 0, 263, 391}, DrawCase{AimStyle::IN_PLACE, 15, 0, 266, 394},
        DrawCase{AimStyle::AIMED, 10, 0, 516, 494},    DrawCase{AimStyle::IN_PLACE, 2, 0, 519, 430},
        DrawCase{AimStyle::AIMED, 3, 0, 525, 436},     DrawCase{AimStyle::AIMED, 9, 0, 528, 439},
        DrawCase{AimStyle::AIMED, 7, 0, 531, 442},     DrawCase{AimStyle::AIMED, 8, 0, 534, 445},
        DrawCase{AimStyle::IN_PLACE, 6, 0, 537, 482},  DrawCase{AimStyle::AIMED, 5, 0, 543, 491},
        DrawCase{AimStyle::AIMED, 6, 0, 558, 500},     DrawCase{AimStyle::AIMED, 1, 0, 564, 488},
        DrawCase{AimStyle::AIMED, 4, 0, 570, 503},     DrawCase{AimStyle::AIMED, 2, 50, 576, 313},
        DrawCase{AimStyle::AIMED, 2, 53, 579, 316},    DrawCase{AimStyle::AIMED, 2, 51, 582, 319},
        DrawCase{AimStyle::AIMED, 2, 55, 585, 322},    DrawCase{AimStyle::AIMED, 2, 56, 588, 325},
        DrawCase{AimStyle::AIMED, 11, 0, 685, 691},    DrawCase{AimStyle::AIMED, 12, 0, 688, 694},
    };

    for (const DrawCase& entry : cases) {
        CAPTURE(entry.glyph);
        TestMatch match({1});
        WeaponDef& weapon = arm(match, entry.aim_style, entry.type);
        change_first_shot(weapon, [&](ShotConfig& shot) { shot.sprite = entry.shot_sprite; });
        Worm& worm = match.worm(1, 1);
        worm.block.aim_angle = 0x8000;
        take_aim_from(match, WormState::IDLE);
        CHECK(worm.animation.glyph == entry.drawing);
        CHECK(worm.animation.queue[1].glyph == entry.glyph);
    }
}

TEST_CASE("a worm in state IDLE_BLOCKED or STUCK draws its weapon as one standing", "[worm weapons]") {
    for (const WormState previous : {WormState::IDLE_BLOCKED, WormState::STUCK}) {
        CAPTURE(previous);
        TestMatch match({1});
        arm(match, AimedType::UZI);
        take_aim_from(match, previous);
        CHECK(match.worm(1, 1).animation.glyph == 488);
        CHECK(match.worm(1, 1).animation.queue[1].glyph == 564);
    }
}

TEST_CASE("a weapon without a drawing animation shows its aim at once", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::TARGETED);
    take_aim_from(match, WormState::IDLE);
    CHECK(match.worm(1, 1).animation.glyph == 412);
}

TEST_CASE("drawing a weapon of aim style 1 type 10 keeps the aim between a quarter and three quarters",
          "[worm weapons]") {
    CHECK(aim_after_drawing(AimStyle::AIMED, 10, WormState::IDLE, 0x1000) == 0x4000);
    CHECK(aim_after_drawing(AimStyle::AIMED, 10, WormState::IDLE, 0xF000) == 0xC000);
    // Taking aim on the move keeps the aim.
    CHECK(aim_after_drawing(AimStyle::AIMED, 10, WormState::WALKING, 0x1000) == 0x1000);
}

TEST_CASE("drawing a weapon of aim style 4 type 2 keeps the aim from a half to 0xD999, in steps of 512",
          "[worm weapons]") {
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 2, WormState::IDLE, 0x1000) == 0x8000);
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 2, WormState::IDLE, 0xF000) == 0xD800);
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 2, WormState::WALKING, 0x1000) == 0x1000);
}

TEST_CASE("drawing a weapon of aim style 4 type 6 keeps the aim within the rope's swing", "[worm weapons]") {
    // Swing 0 from 13107 up: 12800 in steps of 512.
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 6, WormState::IDLE, 0x1000) == 12800);
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 6, WormState::WALKING, 0x1000) == 0x1000);
    TestMatch match({1});
    arm(match, InPlaceType::NINJA_ROPE);
    weapon_def(match.state.setup, Weapon::NINJA_ROPE).options = 1 << 16;
    match.worm(1, 1).block.aim_angle = 0x1000;
    take_aim_from(match, WormState::IDLE);
    CHECK(match.worm(1, 1).block.aim_angle == 0x8000);
}

TEST_CASE("the aim of a weapon of aim style 4 type 4 snaps to a quarter as the worm takes aim", "[worm weapons]") {
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 4, WormState::WALKING, 0x5000) == 0x4000);
    CHECK(aim_after_drawing(AimStyle::IN_PLACE, 4, WormState::WALKING, 0x6000) == 0x8000);
}

TEST_CASE("the aim of a weapon of aim style 4 type 11 snaps to its directions as the worm takes aim",
          "[worm weapons]") {
    const auto aim_at = [](std::int32_t version, std::int32_t angle) {
        TestMatch match({1});
        arm(match, InPlaceType::BLOW_TORCH);
        match.state.settings.logic_version = version;
        match.worm(1, 1).block.aim_angle = angle;
        take_aim_from(match, WormState::WALKING);
        return match.worm(1, 1).block.aim_angle;
    };
    // Before rules 56 the second of six (21845, 21504 in steps of 512) at
    // the lowest; from 56 the third of eight.
    CHECK(aim_at(55, 0x1000) == 21504);
    CHECK(aim_at(55, 0x8000) == 0x8000);
    CHECK(aim_at(56, 0x1000) == 0x6000);
    CHECK(aim_at(56, 0x8000) == 0x8000);
}

TEST_CASE("taking aim keeps the aim in steps of 512, weapon 3's short of straight up", "[worm weapons]") {
    CHECK(aim_after_drawing(AimStyle::TARGETED, 0, WormState::WALKING, 0x8123) == 0x8000);
    CHECK(aim_after_drawing(AimStyle::TARGETED, 0, WormState::WALKING, 0x10000) == 0x10000);
    TestMatch match({1});
    arm(match, AimStyle::TARGETED);
    match.state.setup.weapons[3] = match.state.setup.weapons[HELD];
    match.worm(1, 1).block.weapon = 3;
    match.worm(1, 1).block.aim_angle = 0x10000;
    take_aim_from(match, WormState::WALKING);
    CHECK(match.worm(1, 1).block.aim_angle == 0xFC00);
}

TEST_CASE("taking aim clears the charge and restarts the ease", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon_power = Fixed::from_raw(0x5000);
    block.aim_ease_ramp = 0x4000;
    take_aim_from(match, WormState::WALKING);
    CHECK(block.weapon_power.raw() == 0);
    CHECK(block.aim_ease_ramp == 0);
}

// ---- the shot's start (states FIRING and FIRING_AGAIN) ----

namespace {

void start_shot(TestMatch& match, std::int32_t previous_glyph) {
    as_worm(match, [&](Worm& worm, MatchDelivery& delivery) { enter_firing(worm, previous_glyph, delivery); });
}

}  // namespace

TEST_CASE("a shot starts with a one-frame delay and the scheme's aim snap", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI, FiringMode::STREAM);
    WormBlock& block = match.worm(1, 1).block;
    block.burst_delay_ms = 99;
    match.state.settings.aim_snap_after_shot = 3;
    start_shot(match, 0);
    CHECK(block.fire_delay == 1);
    CHECK(block.aim_snap == 3);
    CHECK(block.burst_delay_ms == 0);
    // The setting is kept as a byte.
    match.state.settings.aim_snap_after_shot = -2;
    start_shot(match, 0);
    CHECK(block.aim_snap == 0xFE);
}

TEST_CASE("the shot's sprite starts at the aim", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.block.aim_angle = 0x7000;
    worm.animation.glyph = 567;
    worm.animation.tail = 3;
    start_shot(match, 567);
    CHECK(worm.animation.glyph == 564);
    CHECK(worm.animation.value == 0x7000);
    CHECK(worm.animation.tail == 1);
}

TEST_CASE("a weapon's sprite showing already goes on, set to the aim", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    Worm& worm = match.worm(1, 1);
    worm.block.aim_angle = 0x7000;
    // Standing still at 0x1000, with a step queued.
    worm.animation.glyph = 564;
    worm.animation.value = 0x1000;
    worm.animation.tail = 1;
    start_shot(match, 564);
    CHECK(worm.animation.glyph == 564);
    CHECK(worm.animation.value == 0x7000);
    CHECK(worm.animation.tail == 1);
}

TEST_CASE("a burst weapon of aim style 1 waits its burst delay in milliseconds between shots", "[worm weapons]") {
    TestMatch match({1});
    WeaponDef& weapon = arm(match, AimedType::UZI, FiringMode::GUNFIRE);
    change_weapon_settings<GunSettings>(weapon, [](GunSettings& gun) { gun.burst_delay_ms = 120; });
    start_shot(match, 0);
    CHECK(match.worm(1, 1).block.burst_delay_ms == 120);
    weapon.options = 1;
    start_shot(match, 0);
    CHECK(match.worm(1, 1).block.burst_delay_ms == 0);
}

TEST_CASE("aim style 1 type 5 winds up for twenty frames", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::SHOTGUN);
    Worm& worm = match.worm(1, 1);
    worm.block.aim_angle = 0x7000;
    start_shot(match, 0);
    CHECK(worm.animation.glyph == 543);
    CHECK(worm.animation.queue[1].glyph == 546);
    CHECK(worm.animation.queue[1].target == 0x7000);
    CHECK(worm.block.fire_delay == 20);
    CHECK(worm.block.reload_sound_due == 1);
}

TEST_CASE("a thrown weapon plays its throw and picks the worm's voice", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::TARGETED);
    start_shot(match, 0);
    const Worm& worm = match.worm(1, 1);
    CHECK(worm.animation.glyph == 412);
    CHECK(worm.animation.queue[1].glyph == 415);
    CHECK(match.state.data.random.match_random == after_draws(1));
}

TEST_CASE("weapons of aim style 4 play sprites of their own as they are used", "[worm weapons]") {
    struct Case {
        std::int32_t type;
        std::int32_t glyph;
        std::uint32_t shows_aim;  // aim_shown after, from 1
    };

    for (const Case& entry : {Case{1, 280, 1}, Case{3, 378, 1}, Case{4, 371, 0}, Case{5, 375, 0}, Case{10, 421, 1},
                              Case{23, 331, 0}, Case{2, 519, 1}}) {
        CAPTURE(entry.type);
        TestMatch match({1});
        arm(match, AimStyle::IN_PLACE, entry.type);
        Worm& worm = match.worm(1, 1);
        worm.block.aim_shown = 1;
        start_shot(match, 0);
        CHECK(worm.animation.glyph == entry.glyph);
        CHECK(worm.animation.tail == 1);
        CHECK(worm.block.aim_shown == entry.shows_aim);
    }

    // Type 9's sprite follows its aim sprite.
    TestMatch match({1});
    arm(match, InPlaceType::PROD);
    start_shot(match, 0);
    CHECK(match.worm(1, 1).animation.glyph == 362);
    CHECK(match.worm(1, 1).animation.queue[1].glyph == 365);
}

TEST_CASE("a weapon of aim style 2 adds nothing to the shot's start", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::SINGLE, PlacingMode::SET_DOWN);
    start_shot(match, 0);
    const Worm& worm = match.worm(1, 1);
    CHECK(worm.animation.glyph == 388);
    CHECK(worm.animation.tail == 1);
    CHECK(worm.block.fire_delay == 1);
    CHECK(match.state.data.random.match_random == 0u);
}

// ---- the recoil (state RECOIL) ----

namespace {

void recoil(TestMatch& match, std::int32_t previous_value) {
    enter_recoil(match.worm(1, 1), previous_value, match.state);
}

struct RecoilCase {
    AimStyle aim_style;
    std::int32_t type;
    std::int32_t glyph;
    std::int32_t start;
    std::int32_t delay;
};

}  // namespace

TEST_CASE("each weapon recoils with a sprite and a delay of its own", "[worm weapons]") {
    // The sprite starts where the shot's left off (0x6000), or at its own
    // start; 0 for none.
    const std::array cases{
        RecoilCase{AimStyle::AIMED, 1, 567, 0x6000, 2},  RecoilCase{AimStyle::AIMED, 2, 591, 0x6000, 5},
        RecoilCase{AimStyle::AIMED, 4, 573, 0x6000, 0},  RecoilCase{AimStyle::AIMED, 5, 549, 0x6000, 10},
        RecoilCase{AimStyle::AIMED, 6, 561, 0x6000, 2},  RecoilCase{AimStyle::AIMED, 3, 0, 0, 0},
        RecoilCase{AimStyle::PLACED, 0, 591, 0x8000, 5}, RecoilCase{AimStyle::TARGETED, 0, 0, 0, 0},
        RecoilCase{AimStyle::IN_PLACE, 1, 284, 0, 0},    RecoilCase{AimStyle::IN_PLACE, 2, 522, 0x6000, 25},
        RecoilCase{AimStyle::IN_PLACE, 3, 381, 0, 0},    RecoilCase{AimStyle::IN_PLACE, 4, 0, 0, 0},
        RecoilCase{AimStyle::NONE, 0, 0, 0, 0},
    };

    for (const RecoilCase& entry : cases) {
        CAPTURE(entry.aim_style, entry.type);
        TestMatch match({1});
        arm(match, entry.aim_style, entry.type);
        Worm& worm = match.worm(1, 1);
        worm.block.fire_delay = 7;
        recoil(match, 0x6000);
        CHECK(worm.animation.glyph == entry.glyph);
        CHECK(worm.animation.value == entry.start);
        CHECK(worm.block.fire_delay == entry.delay);
    }
}

TEST_CASE("from rules 189 the recoil of aim style 1 type 2 cuts the sprite playing short", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::THROWN);
    Worm& worm = match.worm(1, 1);
    worm.animation.glyph = 576;
    worm.animation.speed = 0x10000;
    recoil(match, 0x6000);
    CHECK(worm.animation.glyph == 591);

    TestMatch older({1});
    arm(older, AimedType::THROWN);
    older.state.settings.logic_version = 188;
    Worm& waiting = older.worm(1, 1);
    waiting.animation.glyph = 576;
    waiting.animation.speed = 0x10000;
    recoil(older, 0x6000);
    CHECK(waiting.animation.glyph == 576);
    CHECK(waiting.animation.queue[0].glyph == 591);
}

// ---- between a burst's shots (state BURST_PAUSE) ----

namespace {

void pause_burst(TestMatch& match, std::int32_t previous_glyph, std::int32_t previous_value) {
    enter_between_shots(match.worm(1, 1), previous_glyph, previous_value, match.state);
}

// Whether the weapon's aim sprite shows again between shots, with the
// burst and the turn's shots so far.
bool shows_aim_between(TestMatch& match, std::int32_t glyph, std::int32_t burst_shots, std::int32_t burst_length,
                       std::int32_t shots, std::int32_t shot_limit) {
    Worm& worm = match.worm(1, 1);
    worm.animation = {};
    worm.block.burst_shots = burst_shots;
    worm.block.burst_length = burst_length;
    worm.block.shots = shots;
    worm.block.shot_limit = shot_limit;
    pause_burst(match, 0, 0x6000);
    return worm.animation.glyph == glyph;
}

}  // namespace

TEST_CASE("between a burst's shots a weapon of aim style 1 shows its aim again", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    pause_burst(match, 567, 0x6000);
    CHECK(match.worm(1, 1).animation.glyph == 564);
    CHECK(match.worm(1, 1).animation.value == 0x6000);
}

TEST_CASE("an aim sprite showing already is not queued again", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI);
    pause_burst(match, 564, 0x6000);
    CHECK(match.worm(1, 1).animation.glyph == 0);
    CHECK(match.worm(1, 1).animation.tail == 0);
}

TEST_CASE("after the last shot of a weapon of aim style 1 type 2 the aim stays hidden", "[worm weapons]") {
    TestMatch match({1});
    WeaponDef& weapon = arm(match, AimedType::THROWN);
    change_first_shot(weapon, [](ShotConfig& shot) { shot.sprite = 50; });
    CHECK_FALSE(shows_aim_between(match, 576, 1, 1, 1, 1));
    CHECK(shows_aim_between(match, 576, 1, 2, 1, 1));
    CHECK(shows_aim_between(match, 576, 2, 2, 1, 2));
}

TEST_CASE("a weapon of aim style 2 shows its aim between shots only with shots left", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::SINGLE, PlacingMode::SET_DOWN);
    CHECK_FALSE(shows_aim_between(match, 388, 2, 2, 1, 1));
    CHECK(shows_aim_between(match, 388, 1, 2, 1, 1));
    CHECK(shows_aim_between(match, 388, 2, 2, 1, 2));
}

TEST_CASE("weapons of other aim styles show nothing between shots", "[worm weapons]") {
    for (const AimStyle aim_style : {AimStyle::TARGETED, AimStyle::IN_PLACE}) {
        CAPTURE(aim_style);
        TestMatch match({1});
        arm(match, aim_style, 1);
        CHECK_FALSE(shows_aim_between(match, aim_style == AimStyle::TARGETED ? 412 : 409, 1, 2, 1, 2));
        CHECK(match.worm(1, 1).animation.glyph == 0);
    }
}

// ---- the charge (state CHARGING) ----

namespace {

// The first worm charging weapon `held` (aim style 1, options 3) at `power`.
Worm& charging_at(TestMatch& match, std::int32_t power) {
    arm(match, AimedType::UZI, FiringMode::CHARGED);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::CHARGING);
    worm.block.weapon_power = Fixed::from_raw(power);
    return worm;
}

}  // namespace

TEST_CASE("a charge grows by 873 a frame", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = charging_at(match, 0);
    run(match, tick_charge);
    CHECK(worm.block.weapon_power.raw() == 873);
    CHECK(state_of(worm) == WormState::CHARGING);
    worm.block.weapon_power = Fixed::from_raw(0x10000 - 874);
    run(match, tick_charge);
    CHECK(worm.block.weapon_power.raw() == 0xFFFF);
    CHECK(state_of(worm) == WormState::CHARGING);
}

TEST_CASE("a full charge is held at 1.0 and fires", "[worm weapons]") {
    TestMatch match({1});
    const Worm& worm = charging_at(match, 0xFFFF);
    run(match, tick_charge);
    CHECK(worm.block.weapon_power.raw() == 0x10000);
    CHECK(state_of(worm) == WormState::FIRING);
}

TEST_CASE("with the scheme's falling charge a full charge falls back and fires when it reaches nothing",
          "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.charge_falls_back = true;
    Worm& worm = charging_at(match, 0xFFFF);
    WormBlock& block = worm.block;
    run(match, tick_charge);
    CHECK(block.weapon_power.raw() == 0x10000);
    CHECK(block.weapon_retracting == 1);
    CHECK(state_of(worm) == WormState::CHARGING);
    run(match, tick_charge);
    CHECK(block.weapon_power.raw() == 0x10000 - 873);
    block.weapon_power = Fixed::from_raw(873);
    run(match, tick_charge);
    CHECK(block.weapon_power.raw() == 0);
    CHECK(state_of(worm) == WormState::CHARGING);
    run(match, tick_charge);
    CHECK(block.weapon_power.raw() == 0);
    CHECK(state_of(worm) == WormState::FIRING);
}

TEST_CASE("only a weapon of aim style 1 in hand charges", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = charging_at(match, 0x100);
    worm.block.weapon = 0;
    run(match, tick_charge);
    CHECK(worm.block.weapon_power.raw() == 0x100);
    worm.block.weapon = HELD;
    match.state.setup.weapons[HELD].aim_style = AimStyle::PLACED;
    run(match, tick_charge);
    CHECK(worm.block.weapon_power.raw() == 0x100);
    CHECK(state_of(worm) == WormState::CHARGING);
}

// ---- the shot (states FIRING and FIRING_AGAIN) ----

namespace {

// The first worm firing weapon `held`, its delay run out.
Worm& firing_with(TestMatch& match, AimStyle aim_style, std::int32_t type = 0, std::int32_t options = 0) {
    arm(match, aim_style, type, options);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FIRING);
    return worm;
}

// The launch of the projectile a charged shot (aim style 1, options 3) of
// type `type` spawned, aimed at `angle`, facing `facing`, at half power.
LaunchParams charged_launch(std::int32_t type, std::int32_t angle, std::int32_t facing, std::int32_t version = 400) {
    TestMatch match({1});
    match.state.settings.logic_version = version;
    const ObjectId launcher = add_launcher(match);
    Worm& worm = firing_with(match, AimStyle::AIMED, type, 3);
    worm.block.aim_angle = angle;
    worm.block.facing = facing;
    worm.block.weapon_power = Fixed::from_raw(0x8000);
    run(match, tick_firing);
    const Projectile* const shot = launched(match, launcher);
    REQUIRE(shot != nullptr);
    return shot->block.launch;
}

struct OffsetCase {
    std::int32_t type;
    std::int32_t version;
    std::int32_t ahead;  // pixels along the aim
};

struct FuseCase {
    bool long_fuses;
    std::int8_t rules;
    std::int32_t fuse;
    std::int32_t fuse_ms;
};

struct StatCase {
    std::uint32_t kind;
    bool select_worm_super;
    // The record's counts use_counts[1] to [4].
    std::array<std::uint32_t, 4> counts;
};

}  // namespace

TEST_CASE("a shot waits out its delay", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 1, 1);
    worm.block.fire_delay = 2;
    worm.block.reload_sound_due = 1;
    run(match, tick_firing);
    CHECK(worm.block.fire_delay == 1);
    CHECK_FALSE(shot_left(match));
    CHECK(state_of(worm) == WormState::FIRING);
    // Aim style 1 clears the reload's due sound every frame.
    CHECK(worm.block.reload_sound_due == 0);
}

TEST_CASE("when the delay runs out the shot leaves and the worm recoils", "[worm weapons]") {
    for (const WormState state : {WormState::FIRING, WormState::FIRING_AGAIN}) {
        CAPTURE(state);
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::AIMED, 1, 1);
        worm.entity.block.state = std::to_underlying(state);
        run(match, tick_firing);
        CHECK(shot_left(match));
        CHECK(state_of(worm) == WormState::RECOIL);
        // The recoil of aim style 1 type 1 lasts two frames.
        CHECK(worm.block.fire_delay == 2);
    }
}

TEST_CASE("a shot leaving a worm in another state leaves it in that state", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 1, 1);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.fire_delay == -1);
}

TEST_CASE("a weapon of aim style 1 type 5 fires once its wind-up has played", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 5, 1);
    worm.animation.glyph = 546;
    worm.animation.value = 0x3000;
    worm.animation.speed = 0x10000;
    worm.block.fire_delay = 3;
    run(match, tick_firing);
    CHECK(worm.block.fire_delay == 2);
    CHECK(worm.animation.tail == 0);
    // At the wind-up's end sprite 543 is queued from where 546 is, and the
    // shot waits 25 frames more.
    worm.block.fire_delay = 0;
    run(match, tick_firing);
    CHECK(worm.animation.queue[0].glyph == 543);
    CHECK(worm.animation.queue[0].target == 0x3000);
    CHECK(worm.block.fire_delay == 24);
    CHECK_FALSE(shot_left(match));
    // Showing 543, the delay runs out as for any other weapon.
    worm.animation = {};
    worm.animation.glyph = 543;
    worm.block.fire_delay = 0;
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(state_of(worm) == WormState::RECOIL);
}

TEST_CASE("another weapon of aim style 1 pays no heed to the wind-up sprite", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 4, 1);
    worm.animation.glyph = 546;
    run(match, tick_firing);
    CHECK(shot_left(match));
}

TEST_CASE("a thrown weapon leaves when its throw has played", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::TARGETED);
    worm.animation.value = 0xFFFF;
    run(match, tick_firing);
    CHECK_FALSE(shot_left(match));
    CHECK(worm.block.fire_delay == 0);
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(shot_left(match));
}

TEST_CASE("weapons of aim style 4 types 1, 3, 9 and 23 are used when their sprite has played", "[worm weapons]") {
    for (const std::int32_t type : {1, 3, 9}) {
        CAPTURE(type);
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::IN_PLACE, type);
        worm.animation.value = 0xFFFF;
        run(match, tick_firing);
        CHECK_FALSE(shot_left(match));
        CHECK(worm.block.fire_delay == 0);
        worm.animation.value = 0x10000;
        run(match, tick_firing);
        CHECK(shot_left(match));
    }

    // The Jet Pack's (type 23) puts the worm on it, which takes the ammo.
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 23);
    worm.animation.value = 0xFFFF;
    run(match, tick_firing);
    CHECK(state_of(worm) != WormState::JET_PACK);
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(state_of(worm) == WormState::JET_PACK);
}

TEST_CASE("a weapon of aim style 4 type 4 plays its second sprite before it is used", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 4);
    worm.animation.glyph = 371;
    worm.animation.value = 0xFFFF;
    worm.animation.speed = 0x10000;
    run(match, tick_firing);
    CHECK(worm.animation.tail == 0);
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(worm.animation.queue[0].glyph == 374);
    CHECK_FALSE(shot_left(match));
    worm.animation = {};
    worm.animation.glyph = 374;
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(shot_left(match));
}

TEST_CASE("before rules 175 a girder is placed when its sprite has played, and a teleport at once", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = 174;
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 10);
    worm.animation.value = 0xFFFF;
    run(match, tick_firing);
    CHECK_FALSE(shot_left(match));
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(shot_left(match));

    TestMatch teleport({1});
    teleport.state.settings.logic_version = 174;
    firing_with(teleport, AimStyle::IN_PLACE, 17);
    run(teleport, tick_firing);
    CHECK(shot_left(teleport));
}

TEST_CASE("from rules 175 a girder's place is asked again before it lands; taken, the shot is given back",
          "[worm weapons]") {
    struct Case {
        std::int32_t version;
        std::int32_t handle;
        bool lands;
    };

    for (const Case& test : {Case{175, 1, false}, Case{350, 0, true}, Case{349, 0, false}}) {
        CAPTURE(test.version, test.handle);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        Worm& worm = firing_with(match, AimStyle::IN_PLACE, 17);
        worm.animation.value = 0x10000;
        worm.block.shots = 1;
        worm.block.target_handle = test.handle;
        run(match, tick_firing);
        CHECK(shot_left(match) == test.lands);
        CHECK(worm.block.shots == (test.lands ? 1 : 0));

        if (!test.lands) {
            CHECK(state_of(worm) == WormState::AIMING);
        }
    }
}

TEST_CASE("from rules 175 a girder that still fits where it is placed lands", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = 175;
    match.state.setup.map_width = 200;
    match.state.setup.map_height = 200;
    CollisionMask pixel;
    pixel.width = 1;
    pixel.height = 1;
    pixel.stride = 4;
    pixel.rows = {1, 0, 0, 0};
    match.state.setup.target_images[1] = pixel;
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 17);
    worm.animation.value = 0x10000;
    worm.block.shots = 1;
    worm.block.target_handle = 1;
    worm.block.target_x = 100 << 16;
    worm.block.target_y = 100 << 16;
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(worm.block.shots == 1);
}

TEST_CASE("from rules 175 the Teleport leaves only while the worm still fits at the target", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 10);
    worm.animation.value = 0x10000;
    worm.block.target_x = Fixed::from_raw(0x12C8000).raw();
    worm.block.target_y = Fixed::from_int(200).raw();
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(worm.block.target_x == Fixed::from_int(300).raw());
    // The worm is gone (state TELEPORTING) rather than recoiling.
    CHECK(state_of(worm) == WormState::TELEPORTING);

    // Gone from under it, the shot is given back: to aim, or to waiting to
    // be placed after a later shot.
    for (const WormState state : {WormState::FIRING, WormState::FIRING_AGAIN}) {
        CAPTURE(state);
        TestMatch blocked({1});
        Worm& stuck = firing_with(blocked, AimStyle::IN_PLACE, 10);
        stuck.entity.block.state = std::to_underlying(state);
        stuck.animation.value = 0x10000;
        stuck.block.shots = 1;
        stuck.block.target_y = Fixed::from_int(1000).raw();
        run(blocked, tick_firing);
        CHECK_FALSE(shot_left(blocked));
        CHECK(stuck.block.shots == 0);
        CHECK(state_of(stuck) == (state == WormState::FIRING_AGAIN ? WormState::AWAITING_SPAWN : WormState::AIMING));
    }
}

TEST_CASE("other weapons leave when the delay runs out", "[worm weapons]") {
    for (const auto& [aim_style, type] :
         {std::pair{AimStyle::IN_PLACE, 2}, std::pair{AimStyle::PLACED, 1}, std::pair{AimStyle::NONE, 0}}) {
        CAPTURE(aim_style, type);
        TestMatch match({1});
        firing_with(match, aim_style, type);
        run(match, tick_firing);
        CHECK(shot_left(match));
    }
}

TEST_CASE("a charged shot leaves from the worm along its aim, at its power", "[worm weapons]") {
    TestMatch match({1});
    const ObjectId launcher = add_launcher(match);
    Worm& worm = firing_with(match, AimStyle::AIMED, 0, 3);
    WormBlock& block = worm.block;
    block.aim_angle = 0x8000;
    block.weapon_power = Fixed::from_raw(0x8000);
    block.target_x = 300 * 0x10000;
    block.target_y = 7 * 0x10000;
    block.bounce_setting = Bounce::HIGH;
    block.fuse_setting = 2;
    worm.entity.block.targetable = 0;
    run(match, tick_firing);
    const Projectile* const shot = launched(match, launcher);
    REQUIRE(shot != nullptr);
    const LaunchParams& launch = shot->block.launch;
    CHECK(launch.team == 1);
    CHECK(launch.worm == 1);
    CHECK(launch.x == Fixed::from_int(130));
    CHECK(launch.y == Fixed::from_int(500));
    // Level and facing right: half power times 24 pixels a frame.
    CHECK(launch.speed_x == Fixed::from_int(12));
    CHECK(launch.speed_y == Fixed{});
    CHECK(launch.target_x == Fixed::from_int(300));
    CHECK(launch.target_y == Fixed::from_int(7));
    CHECK(launch.cycle == 0);
    CHECK(launch.bounce == 60);
    CHECK(launch.fuse_ms == 3000);
    // The worm is out of the way of its own shot only while it spawns.
    CHECK(worm.entity.block.targetable == 1u);
    // The aim's waver is drawn even for a weapon that does not waver.
    CHECK(match.state.data.random.match_random == after_draws(1));
}

TEST_CASE("facing left the aim is mirrored, and an aim of 0 points straight down", "[worm weapons]") {
    const LaunchParams left = charged_launch(0, 0x8000, -1);
    CHECK(left.speed_x == Fixed::from_int(-12));
    CHECK(left.speed_y == Fixed{});

    for (const std::int32_t facing : {1, -1}) {
        CAPTURE(facing);
        const LaunchParams down = charged_launch(0, 0, facing);
        CHECK(down.speed_x == Fixed{});
        CHECK(down.speed_y == Fixed::from_int(12));
    }
}

TEST_CASE("some weapons of aim style 1 leave from further along the aim", "[worm weapons]") {
    const std::array cases{
        OffsetCase{3, 400, 14},  OffsetCase{7, 400, 14}, OffsetCase{10, 400, 6}, OffsetCase{11, 400, 14},
        OffsetCase{12, 400, 14}, OffsetCase{11, 33, 0},  OffsetCase{12, 33, 0},  OffsetCase{0, 400, 0},
    };

    for (const OffsetCase& entry : cases) {
        CAPTURE(entry.type, entry.version);
        const LaunchParams launch = charged_launch(entry.type, 0x8000, 1, entry.version);
        CHECK(launch.x == Fixed::from_int(130 + entry.ahead));
        CHECK(launch.y == Fixed::from_int(500));
    }
}

TEST_CASE("the Flame Thrower's flame starts 3 pixels ahead and steps along the aim to the landscape",
          "[worm weapons]") {
    struct Case {
        std::int32_t wall;  // the first solid column ahead, 0 for none
        std::int32_t facing;
        std::int32_t x;
    };

    // The worm stands at (130, 500), aiming level.
    for (const Case& entry : {Case{0, 1, 141}, Case{136, 1, 136}, Case{133, 1, 133}, Case{0, -1, 119}}) {
        CAPTURE(entry.wall, entry.facing);
        TestMatch match({1});
        const ObjectId launcher = add_launcher(match);
        Worm& worm = firing_with(match, AimStyle::AIMED, std::to_underlying(AimedType::FLAME_THROWER), 3);
        worm.block.aim_angle = 0x8000;
        worm.block.facing = entry.facing;
        match.state.landscape.mask = testing::empty_mask(256, 600);

        if (entry.wall != 0) {
            testing::fill(match.state.landscape.mask, entry.wall, 400, entry.wall + 50, 600);
        }

        run(match, tick_firing);
        const Projectile* const shot = launched(match, launcher);
        REQUIRE(shot != nullptr);
        CHECK(shot->block.launch.x == Fixed::from_int(entry.x));
        CHECK(shot->block.launch.y == Fixed::from_int(500));
    }
}

TEST_CASE("a weapon of aim style 1 at a fixed speed shoots an arrow at twenty times its aim", "[worm weapons]") {
    TestMatch match({1});
    const ObjectId launcher = add_launcher(match);
    Worm& worm = firing_with(match, AimStyle::AIMED, 0, std::to_underlying(FiringMode::FIXED_SPEED));
    worm.block.aim_angle = 0x6000;
    run(match, tick_firing);
    const LaunchAim aimed = launch_aim(worm, match.state.setup.weapons[HELD], match.state);
    const Arrow* arrow = nullptr;

    for (const ObjectId child : match.state.objects.at(launcher).children.slots()) {
        if (const auto* const node = match.state.objects.find(child)) {
            if (const auto* const found = std::get_if<Arrow>(&node->kind)) {
                arrow = found;
            }
        }
    }

    REQUIRE(arrow != nullptr);
    CHECK(arrow->block.launch.speed_x == Fixed::from_raw(wh::math::wrapping_mul(aimed.dx.raw(), 20)));
    CHECK(arrow->block.launch.speed_y == Fixed::from_raw(wh::math::wrapping_mul(aimed.dy.raw(), 20)));
}

TEST_CASE("a burst shot of aim style 2 leaves from the worm, a jumping worm's fall added", "[worm weapons]") {
    TestMatch match({1});
    const ObjectId launcher = add_launcher(match);
    Worm& worm = firing_with(match, AimStyle::PLACED, 1, 2);
    worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    worm.entity.block.speed_y = Fixed::from_raw(0x30000);
    worm.block.weapon_power = Fixed::from_raw(3276);
    run(match, tick_firing);
    const Projectile* const shot = launched(match, launcher);
    REQUIRE(shot != nullptr);
    // Dropped ahead, 0.8 of a quarter turn down, at its power.
    const LaunchAim aimed = launch_aim(worm, match.state.setup.weapons[HELD], match.state);
    CHECK(shot->block.launch.x == Fixed::from_int(130));
    CHECK(shot->block.launch.speed_x ==
          Fixed::from_raw(wh::math::wrapping_mul((Fixed::from_raw(3276) * aimed.dx).raw(), 24)));
    CHECK(shot->block.launch.speed_y ==
          Fixed::from_raw(wh::math::wrapping_mul((Fixed::from_raw(3276) * aimed.dy).raw(), 24)) +
              Fixed::from_raw(0x30000));

    TestMatch standing({1});
    const ObjectId standing_launcher = add_launcher(standing);
    Worm& still = firing_with(standing, AimStyle::PLACED, 1, 2);
    still.entity.block.speed_y = Fixed::from_raw(0x30000);
    run(standing, tick_firing);
    const Projectile* const level = launched(standing, standing_launcher);
    REQUIRE(level != nullptr);
    CHECK(level->block.launch.speed_y == Fixed{});
}

TEST_CASE("the bounce setting sends the shot at 30 or 60 percent, any other at none", "[worm weapons]") {
    for (const auto& [setting, bounce] : {std::pair{0, 30}, std::pair{1, 60}, std::pair{2, 0}}) {
        CAPTURE(setting);
        TestMatch match({1});
        const ObjectId launcher = add_launcher(match);
        Worm& worm = firing_with(match, AimStyle::AIMED, 0, 3);
        worm.block.bounce_setting = static_cast<Bounce>(setting);
        run(match, tick_firing);
        const Projectile* const shot = launched(match, launcher);
        REQUIRE(shot != nullptr);
        CHECK(shot->block.launch.bounce == bounce);
    }
}

TEST_CASE("a fuse setting in range gives the shot its fuse", "[worm weapons]") {
    const std::array cases{
        FuseCase{false, 0, 0, 1000},
        FuseCase{false, 0, 4, 5000},
        FuseCase{false, 0, 5, 0},
        FuseCase{false, 0, -1, 0},
        FuseCase{true, 26, 9, 10000},
        FuseCase{true, 26, 10, 0},
        FuseCase{true, 26, -1, 0},
        FuseCase{true, 27, 9, 10000},
        FuseCase{true, 27, 10, 0},
        // From rules 27 a long fuse of -1 is in range, at 0 seconds.
        FuseCase{true, 27, -1, 0},
        FuseCase{false, 32, 255, 0},
    };

    for (const FuseCase& entry : cases) {
        CAPTURE(entry.long_fuses, entry.rules, entry.fuse);
        TestMatch match({1});
        match.state.settings.long_fuses = entry.long_fuses;
        match.state.settings.emulation_bucket = entry.rules;
        const ObjectId launcher = add_launcher(match);
        Worm& worm = firing_with(match, AimStyle::AIMED, 0, 3);
        worm.block.fuse_setting = entry.fuse;
        run(match, tick_firing);
        const Projectile* const shot = launched(match, launcher);
        REQUIRE(shot != nullptr);
        CHECK(shot->block.launch.fuse_ms == entry.fuse_ms);
    }
}

TEST_CASE("weapons 34 and 36 aimed at no handle use up the turn's shots", "[worm weapons]") {
    struct Case {
        std::uint32_t kind;
        std::int32_t handle;
        std::int32_t shots;
    };

    for (const Case& entry : {Case{34, 0, 3}, Case{36, 0, 3}, Case{34, 2, 1}, Case{36, 2, 1}, Case{35, 0, 1}}) {
        CAPTURE(entry.kind, entry.handle);
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::AIMED, 0, 1);
        match.state.setup.weapons[entry.kind] = match.state.setup.weapons[HELD];
        worm.block.weapon = entry.kind;
        worm.block.target_handle = entry.handle;
        worm.block.shots = 1;
        worm.block.shot_limit = 3;
        run(match, tick_firing);
        CHECK(worm.block.shots == entry.shots);
    }
}

TEST_CASE("the shot tells the manager and the team which weapon left, with the turn's shots", "[worm weapons]") {
    // Weapon `held` ends the turn and gives a retreat of 3 seconds.
    const auto shoot = [](std::int32_t shots, std::uint32_t repeating, auto check) {
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::AIMED, 0, 1);
        WeaponDef& weapon = match.state.setup.weapons[HELD];
        weapon.ends_turn = 1;
        weapon.retreat_time = 3000;
        ManagerTurnBlock& turn = match.manager().turn;
        turn.team = 1;
        turn.worm = 1;
        worm.block.shots = shots;
        worm.block.shot_limit = 2;
        worm.block.repeat_count = repeating;
        run(match, tick_firing);
        // The team owes the weapon's ammunition (word 0, the team), and the
        // manager read weapon 5 (word 7), which ends the turn.
        CHECK(match.team(1).block.ammo_owed == 1);
        CHECK(turn.fired == 1u);
        check(turn, worm);
    };
    // A shot of the two left (words 2 and 3) ends the worm's turn; without a
    // repeat running (word 6) the retreat is the weapon's.
    shoot(1, 0, [](const ManagerTurnBlock& turn, const Worm& worm) {
        CHECK(turn.worm_turn_ended == 1u);
        CHECK(worm.block.turn_ending == 1u);
        CHECK(turn.retreat_time_total_ms == 3000u);
    });
    // With the shots used up (2 of 2) the manager does not end the worm's
    // turn here.
    shoot(2, 0, [](const ManagerTurnBlock& turn, const Worm& worm) {
        CHECK(turn.worm_turn_ended == 0u);
        CHECK(worm.block.turn_ending == 0u);
    });
    // A repeating weapon's shot sets no retreat.
    shoot(1, 1, [](const ManagerTurnBlock& turn, const Worm&) { CHECK(turn.retreat_time_total_ms == 0u); });
}

TEST_CASE("a shot counts in the worm's record by the weapon's kind", "[worm weapons]") {
    const std::array cases{
        StatCase{50, false, {1, 1, 0, 1}}, StatCase{62, false, {0, 0, 1, 0}}, StatCase{70, false, {0, 0, 1, 0}},
        StatCase{61, false, {0, 0, 0, 1}}, StatCase{28, false, {1, 0, 0, 0}}, StatCase{4, false, {0, 1, 0, 0}},
        StatCase{59, false, {0, 0, 0, 0}}, StatCase{59, true, {0, 0, 0, 1}},  StatCase{1, false, {0, 0, 0, 0}},
    };

    for (const StatCase& entry : cases) {
        CAPTURE(entry.kind, entry.select_worm_super);
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::AIMED, 0, 1);
        match.state.setup.weapons[entry.kind] = match.state.setup.weapons[HELD];
        match.state.setup.select_worm_super = entry.select_worm_super ? 1 : 0;
        worm.block.weapon = entry.kind;
        run(match, tick_firing);
        const WormRecord& record = match.record(1, 1);
        CHECK(record.use_counts[1] == entry.counts[0]);
        CHECK(record.use_counts[2] == entry.counts[1]);
        CHECK(record.use_counts[3] == entry.counts[2]);
        CHECK(record.use_counts[4] == entry.counts[3]);
    }
}

TEST_CASE("a shot of aim style 1 types 1, 4, 5 and 6 throws out its spent case", "[worm weapons]") {
    for (const std::int32_t type : {1, 4, 5, 6, 2}) {
        CAPTURE(type);
        TestMatch match({1});
        Worm& worm = firing_with(match, AimStyle::AIMED, type, 1);
        match.state.world.water.gravity = 0x1234;
        run(match, tick_firing);
        CHECK(match.state.data.random.secondary_random == (type == 2 ? 0u : after_secondary_draws(2)));
        const std::vector<CaseEjected> cases = match.events.told<CaseEjected>();

        if (type == 2) {
            CHECK(cases.empty());
            continue;
        }

        REQUIRE(cases.size() == 1);
        CHECK(cases[0] == CaseEjected{.x = worm.entity.block.x,
                                      .y = worm.entity.block.y,
                                      .facing = worm.block.facing,
                                      .shotgun = type == 5,
                                      .gravity = 0x1234,
                                      .secondary_random = 0});
    }

    TestMatch burst({1});
    firing_with(burst, AimStyle::PLACED, 1, 1);
    run(burst, tick_firing);
    CHECK(burst.state.data.random.secondary_random == 0u);
}

TEST_CASE("a worm's launch that reaches unported code is reported", "[worm weapons]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        std::int32_t options;
        std::string_view note;
    };

    for (const Case& entry : {// A timed charge with no launcher in the match.
                              Case{AimStyle::PLACED, 1, 3, "a timed charge without its launcher"}}) {
        CAPTURE(entry.aim_style, entry.type, entry.options);
        TestMatch match({1});
        Worm& worm = firing_with(match, entry.aim_style, entry.type, entry.options);
        worm.animation.value = 0x10000;
        run(match, tick_firing);
        CHECK(shot_left(match));
        CHECK(noted(match.state, entry.note));
    }
}

TEST_CASE("a firing mode or in-place type the launcher does not know fires nothing", "[worm weapons]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        std::int32_t options;
    };

    for (const Case& entry :
         {Case{AimStyle::AIMED, 0, 0}, Case{AimStyle::IN_PLACE, 0, 0}, Case{AimStyle::IN_PLACE, 25, 0}}) {
        CAPTURE(entry.aim_style, entry.type, entry.options);
        TestMatch match({1});
        Worm& worm = firing_with(match, entry.aim_style, entry.type, entry.options);
        worm.animation.value = 0x10000;
        run(match, tick_firing);
        CHECK(shot_left(match));
        CHECK(match.state.unported.parts.empty());
    }
}

TEST_CASE("the shots of Skip Go, Surrender and a utility act on the turn and the team", "[worm weapons]") {
    TestMatch skip({1});
    Worm& skipper = firing_with(skip, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::SKIP_GO));
    skipper.animation.value = 0x10000;
    run(skip, tick_firing);
    CHECK(skip.record(1, 1).turn_seconds == 7);
    CHECK(skip.state.unported.parts.empty());

    TestMatch give_up({1});
    Worm& quitter = firing_with(give_up, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::SURRENDER));
    quitter.animation.value = 0x10000;
    run(give_up, tick_firing);
    CHECK(give_up.state.data.teams.teams[0].eliminated == 1u);
    CHECK(give_up.state.unported.parts.empty());

    TestMatch low_gravity({1});
    Worm& user = firing_with(low_gravity, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::UTILITY));
    user.animation.value = 0x10000;
    run(low_gravity, tick_firing);
    CHECK((low_gravity.state.data.teams.teams[0].flags & 1u) != 0);
    CHECK(low_gravity.state.unported.parts.empty());
}

TEST_CASE("a gun's shot wobbles by the weapon's spread and fires its pellets", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 0, 2);
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Fire Punch's shot throws the worm into state FIRE_PUNCH", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, std::to_underlying(InPlaceType::FIRE_PUNCH));
    worm.animation.value = 0x10000;
    run(match, tick_firing);
    CHECK(state_of(worm) == WormState::FIRE_PUNCH);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a burst weapon of aim style 2 goes on firing by itself every 500 ms", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::PLACED, 1, 1);
    // Left standing, so that no state change follows the shot.
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.count_setting = 3;
    run(match, tick_firing);
    CHECK(worm.block.repeat_count == 3u);
    CHECK(worm.block.repeat_number == 2);
    CHECK(worm.block.repeat_delay_ms == 500);
    CHECK(worm.block.repeat_weapon == weapon_kind(HELD));
    CHECK(match.record(1, 1).turn_running == 1u);
}

TEST_CASE("before rules 21 a repeating weapon does not keep the turn running", "[worm weapons]") {
    TestMatch match({1});
    match.state.settings.logic_version = 20;
    Worm& worm = firing_with(match, AimStyle::PLACED, 1, 1);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.block.count_setting = 3;
    run(match, tick_firing);
    CHECK(worm.block.repeat_count == 3u);
    CHECK(match.record(1, 1).turn_running == 0u);
}

TEST_CASE("only burst weapons of aim style 2 with a type repeat", "[worm weapons]") {
    for (const auto& [aim_style, type] : {std::pair{AimStyle::PLACED, 0}, std::pair{AimStyle::AIMED, 1}}) {
        CAPTURE(aim_style, type);
        TestMatch match({1});
        Worm& worm = firing_with(match, aim_style, type, 1);
        worm.entity.block.state = std::to_underlying(WormState::IDLE);
        worm.block.count_setting = 3;
        run(match, tick_firing);
        CHECK(shot_left(match));
        CHECK(worm.block.repeat_count == 0u);
    }
}

TEST_CASE("a worm with no weapon starts no repeats", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::PLACED, 1, 1);
    // Kind 0's definition is a burst weapon too.
    match.state.setup.weapons[0] = match.state.setup.weapons[HELD];
    worm.block.weapon = 0;
    worm.block.count_setting = 3;
    run(match, tick_firing);
    CHECK(shot_left(match));
    CHECK(worm.block.repeat_count == 0u);
}

// ---- the recoil's frames (state RECOIL) ----

namespace {

// The first worm WormState::RECOIL from weapon `held`.
Worm& recoiling_with(TestMatch& match, AimStyle aim_style, std::int32_t type) {
    arm(match, aim_style, type);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::RECOIL);
    return worm;
}

// The aim after a recoil whose weapon repeats or not, with the scheme's
// aim snap kept from the shot.
std::int32_t aim_after_recoil(std::uint32_t repeating, std::uint8_t snap, std::int32_t angle) {
    TestMatch match({1});
    Worm& worm = recoiling_with(match, AimStyle::AIMED, 1);
    worm.block.repeat_count = repeating;
    worm.block.aim_snap = snap;
    worm.block.aim_angle = angle;
    run(match, tick_recoil);
    return worm.block.aim_angle;
}

}  // namespace

TEST_CASE("the recoil waits out its delay", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = recoiling_with(match, AimStyle::AIMED, 1);
    worm.block.fire_delay = 2;
    run(match, tick_recoil);
    CHECK(worm.block.fire_delay == 1);
    CHECK(state_of(worm) == WormState::RECOIL);
}

TEST_CASE("after the recoil the worm waits for the rest of its burst", "[worm weapons]") {
    TestMatch match({1});
    const Worm& worm = recoiling_with(match, AimStyle::AIMED, 1);
    run(match, tick_recoil);
    CHECK(state_of(worm) == WormState::BURST_PAUSE);
    CHECK(worm.block.fire_delay == -1);
}

TEST_CASE("after the recoil a worm whose weapon repeats stands", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = recoiling_with(match, AimStyle::AIMED, 1);
    worm.block.repeat_count = 1;
    run(match, tick_recoil);
    CHECK(state_of(worm) == WormState::IDLE);
}

TEST_CASE("weapons of aim style 4 types 1 and 3 recover once their sprite has played", "[worm weapons]") {
    for (const std::int32_t type : {1, 3}) {
        CAPTURE(type);
        TestMatch match({1});
        Worm& worm = recoiling_with(match, AimStyle::IN_PLACE, type);
        worm.animation.value = 0xFFFF;
        run(match, tick_recoil);
        CHECK(state_of(worm) == WormState::RECOIL);
        CHECK(worm.block.fire_delay == 0);
        worm.animation.value = 0x10000;
        run(match, tick_recoil);
        CHECK(state_of(worm) == WormState::BURST_PAUSE);
    }

    // The other types and aim styles count the delay down from the start.
    for (const auto& [aim_style, type] : {std::pair{AimStyle::IN_PLACE, 2}, std::pair{AimStyle::AIMED, 1}}) {
        CAPTURE(aim_style, type);
        TestMatch match({1});
        const Worm& worm = recoiling_with(match, aim_style, type);
        run(match, tick_recoil);
        CHECK(state_of(worm) == WormState::BURST_PAUSE);
    }
}

TEST_CASE("from 3 the scheme's aim snap after a shot points the aim at a quarter", "[worm weapons]") {
    // Below a quarter it snaps to a half, below a half to 0, below three
    // quarters to straight up, and from three quarters to a half.
    for (const auto& [angle, snapped] : {std::pair{0, 0x8000}, std::pair{0x3FFF, 0x8000}, std::pair{0x4000, 0},
                                         std::pair{0x7FFF, 0}, std::pair{0x8000, 0x10000}, std::pair{0xBFFF, 0x10000},
                                         std::pair{0xC000, 0x8000}, std::pair{0x10000, 0x8000}}) {
        CAPTURE(angle);
        CHECK(aim_after_recoil(0, 3, angle) == snapped);
    }

    TestMatch match({1});
    Worm& worm = recoiling_with(match, AimStyle::AIMED, 1);
    worm.block.aim_snap = 3;
    run(match, tick_recoil);
    // The snap happens once.
    CHECK(worm.block.aim_snap == 0);
}

TEST_CASE("the aim snap of a repeating weapon starts from 2", "[worm weapons]") {
    CHECK(aim_after_recoil(0, 2, 0x3000) == 0x3000);
    CHECK(aim_after_recoil(1, 2, 0x3000) == 0x8000);
    CHECK(aim_after_recoil(1, 1, 0x3000) == 0x3000);
    // The setting is a signed byte.
    CHECK(aim_after_recoil(1, 0xFF, 0x3000) == 0x3000);
}

// ---- between a burst's shots (state BURST_PAUSE) ----

namespace {

// The first worm between the shots of a burst of weapon `held`.
Worm& between_shots_with(TestMatch& match, std::int32_t burst_shots, std::int32_t burst_length) {
    arm(match, AimedType::UZI, FiringMode::STREAM);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::BURST_PAUSE);
    worm.block.burst_shots = burst_shots;
    worm.block.burst_length = burst_length;
    return worm;
}

}  // namespace

TEST_CASE("after its burst a worm with shots left takes aim again", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = between_shots_with(match, 3, 3);
    worm.block.shots = 1;
    worm.block.shot_limit = 2;
    run(match, tick_between_shots);
    CHECK(state_of(worm) == WormState::AIMING);
    CHECK(worm.block.weapon == HELD);
}

TEST_CASE("after its burst a worm without shots left stands and puts its weapon away", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = between_shots_with(match, 3, 3);
    worm.block.shots = 2;
    worm.block.shot_limit = 2;
    run(match, tick_between_shots);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.weapon == 0u);
}

TEST_CASE("after its burst an inactive worm stands", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = between_shots_with(match, 3, 3);
    worm.block.active = 0;
    worm.block.shots = 1;
    worm.block.shot_limit = 2;
    run(match, tick_between_shots);
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.weapon == HELD);
}

TEST_CASE("between a burst's shots the delay counts down by 20 ms a frame, then the next shot starts",
          "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = between_shots_with(match, 1, 3);
    worm.block.burst_delay_ms = 40;
    run(match, tick_between_shots);
    CHECK(worm.block.burst_delay_ms == 20);
    CHECK(state_of(worm) == WormState::BURST_PAUSE);
    run(match, tick_between_shots);
    CHECK(worm.block.burst_shots == 2);
    CHECK(state_of(worm) == WormState::FIRING);
}

// ---- the launch's direction ----

namespace {

struct AimCase {
    AimStyle aim_style;
    std::int32_t type;
    std::int32_t facing;
    std::int32_t aim_angle;
    std::int32_t version;
};

LaunchAim aim_for(const AimCase& entry, std::int32_t direction = 0) {
    TestMatch match({1});
    match.state.settings.logic_version = entry.version;
    const WeaponDef& weapon = arm(match, entry.aim_style, entry.type);
    Worm& worm = match.worm(1, 1);
    worm.block.facing = entry.facing;
    worm.block.aim_angle = entry.aim_angle;
    worm.block.target_direction = direction;
    return launch_aim(worm, weapon, match.state);
}

Fixed sine_of(std::int32_t angle) { return wh::math::sine(wh::math::Angle{static_cast<std::uint16_t>(angle)}); }

Fixed cosine_of(std::int32_t angle) { return wh::math::cosine(wh::math::Angle{static_cast<std::uint16_t>(angle)}); }

}  // namespace

TEST_CASE("aim styles 2 to 4 launch from the worm along their own directions", "[worm weapons]") {
    struct Along {
        AimCase aim;
        std::int32_t angle;  // the direction's angle
        bool mirrored;       // its x turned round after
    };

    const std::array cases{
        // Dropped ahead, 0.8 of a quarter turn down.
        Along{AimCase{AimStyle::PLACED, 1, 1, 0, 400}, 0xCCCC / 2, false},
        Along{AimCase{AimStyle::PLACED, 1, -1, 0, 400}, 0x13334 / 2, false},
        // The bat, the kamikaze and the rope along the aim, mirrored facing left.
        Along{AimCase{AimStyle::IN_PLACE, 2, 1, 0x6000, 400}, 0x3000, false},
        Along{AimCase{AimStyle::IN_PLACE, 4, -1, 0x6000, 400}, 0xD000, false},
        Along{AimCase{AimStyle::IN_PLACE, 6, 1, 0x6000, 400}, 0x3000, false},
        // The blow torch: a third of the aim around the level, to steps of 256,
        // from rules 56; before them along the aim.
        Along{AimCase{AimStyle::IN_PLACE, 11, 1, 0x9000, 56}, 0x4A00, false},
        Along{AimCase{AimStyle::IN_PLACE, 11, -1, 0x1000, 56}, 0xF500, true},
        Along{AimCase{AimStyle::IN_PLACE, 11, -1, 0x6000, 55}, 0xD000, false},
    };

    for (const Along& entry : cases) {
        CAPTURE(entry.aim.aim_style, entry.aim.type, entry.aim.facing, entry.aim.version);
        const LaunchAim aimed = aim_for(entry.aim);
        CHECK(aimed.x == Fixed::from_int(130));
        CHECK(aimed.y == Fixed::from_int(500));
        CHECK(aimed.dx == (entry.mirrored ? -sine_of(entry.angle) : sine_of(entry.angle)));
        CHECK(aimed.dy == cosine_of(entry.angle));
    }
}

TEST_CASE("a targeted launch points the cursor's way; the dragon ball leaves ahead of the worm", "[worm weapons]") {
    const LaunchAim targeted = aim_for(AimCase{AimStyle::TARGETED, 0, 1, 0, 400}, -1);
    CHECK(targeted.dx == Fixed::from_int(-1));
    CHECK(targeted.dy == Fixed{});

    const LaunchAim punch = aim_for(AimCase{AimStyle::IN_PLACE, 3, -1, 0x6000, 400});
    CHECK(punch.x == Fixed::from_int(126));
    CHECK(punch.y == Fixed::from_int(497));
    CHECK(punch.dx == Fixed::from_int(-1));
    CHECK(punch.dy == Fixed{});
}

TEST_CASE("the other launches leave from the worm with no direction", "[worm weapons]") {
    for (const AimCase& entry :
         {AimCase{AimStyle::IN_PLACE, 10, 1, 0x6000, 400}, AimCase{AimStyle::NONE, 0, 1, 0x6000, 400}}) {
        CAPTURE(entry.aim_style, entry.type);
        const LaunchAim aimed = aim_for(entry);
        CHECK(aimed.x == Fixed::from_int(130));
        CHECK(aimed.y == Fixed::from_int(500));
        CHECK(aimed.dx == Fixed{});
        CHECK(aimed.dy == Fixed{});
    }
}

// ---- weapons used in flight ----

TEST_CASE("a charged weapon in flight leaves along the worm's speed, a 24th of it the power", "[worm weapons]") {
    for (const auto& [type, ahead] : {std::pair{AimedType::BAZOOKA, true}, std::pair{AimedType::THROWN, false},
                                      std::pair{AimedType::HOMING_PIGEON, true}, std::pair{AimedType::MORTAR, true},
                                      std::pair{AimedType::HOMING_MISSILE, true}}) {
        CAPTURE(type);
        TestMatch match({1});
        const ObjectId launcher = add_launcher(match);
        arm(match, type, FiringMode::CHARGED);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.speed_x = Fixed::from_raw(0x30000);
        worm.entity.block.speed_y = Fixed::from_raw(-0x40000);
        Fixed dx = worm.entity.block.speed_x;
        Fixed dy = worm.entity.block.speed_y;
        const Fixed length = wh::math::normalize(dx, dy, 400);
        run(match, drop_charged_shot);
        const Projectile* const shot = launched(match, launcher);
        REQUIRE(shot != nullptr);
        const std::int32_t along = ahead ? 14 : 0;
        CHECK(shot->block.launch.x.raw() == worm.entity.block.x.raw() + along * dx.raw());
        CHECK(shot->block.launch.y.raw() == worm.entity.block.y.raw() + along * dy.raw());
        CHECK(worm.block.weapon_power.raw() == length.raw() / 24);
        // The weapon is put away.
        CHECK(worm.block.weapon == 0u);
        CHECK(worm.block.burst_length == 1);
    }
}

TEST_CASE("a charged weapon from a worm that hardly moves falls straight down", "[worm weapons]") {
    TestMatch match({1});
    const ObjectId launcher = add_launcher(match);
    arm(match, AimedType::THROWN, FiringMode::CHARGED);
    Worm& worm = match.worm(1, 1);
    worm.entity.block.speed_x = Fixed::from_raw(0x1000);
    run(match, drop_charged_shot);
    const Projectile* const shot = launched(match, launcher);
    REQUIRE(shot != nullptr);
    CHECK(shot->block.launch.speed_x == Fixed());
    CHECK(shot->block.launch.speed_y.raw() > 0);
    CHECK(worm.block.weapon_power.raw() == 0x1000 / 24);
}

TEST_CASE("a placed weapon in flight: its power by its placing, put away after a single", "[worm weapons]") {
    struct Case {
        PlacingMode mode;
        std::int32_t power;
    };

    for (const Case& test : {Case{PlacingMode::SET_DOWN, 3276}, Case{PlacingMode::TIMED_CHARGE, 3276},
                             Case{PlacingMode::DROPPED, (40 << 16) / 100}, Case{static_cast<PlacingMode>(4), 0}}) {
        CAPTURE(test.mode);
        TestMatch match({1});
        add_launcher(match);
        WeaponDef& weapon = arm(match, PlacedType::SINGLE, test.mode);
        set_fixed_power(weapon, 40);
        const Worm& worm = match.worm(1, 1);
        run(match, drop_placed_weapon);
        CHECK(worm.block.weapon_power.raw() == test.power);
        CHECK(worm.block.weapon == 0u);
        CHECK(match.events.told<WeaponUsed>().size() == 1u);
    }
}

TEST_CASE("a burst of placed weapons in flight keeps to the turn's shot limit unless the scheme lifts it",
          "[worm weapons]") {
    struct Case {
        std::int32_t version;
        bool past_limit;
        std::int32_t shots;
        bool drops;
    };

    for (const Case& test : {Case{400, false, 1, true}, Case{400, false, 2, false}, Case{400, true, 2, true},
                             Case{51, false, 2, false}, Case{51, false, 1, true}}) {
        CAPTURE(test.version, test.past_limit, test.shots);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        match.state.settings.drops_past_shot_limit = test.past_limit;
        add_launcher(match);
        arm(match, static_cast<PlacedType>(2), PlacingMode::DROPPED);
        WormBlock& block = match.worm(1, 1).block;
        block.shots = test.shots;
        block.shot_limit = 2;
        block.count_setting = 3;
        run(match, drop_placed_weapon);
        CHECK(match.events.told<WeaponUsed>().size() == (test.drops ? 1u : 0u));

        if (test.drops) {
            // The rest of the burst repeats by itself; the weapon stays out.
            CHECK(block.burst_length == 3);
            CHECK(block.repeat_number == 2u);
            CHECK(block.weapon == HELD);
        }
    }
}

TEST_CASE("a burst of one placed weapon in flight is put away", "[worm weapons]") {
    TestMatch match({1});
    add_launcher(match);
    arm(match, static_cast<PlacedType>(2), PlacingMode::DROPPED);
    WormBlock& block = match.worm(1, 1).block;
    block.shot_limit = 2;
    block.count_setting = 1;
    run(match, drop_placed_weapon);
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
    CHECK(block.weapon == 0u);
}

TEST_CASE("a targeted weapon in flight fires at once and is put away", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimStyle::TARGETED);
    WormBlock& block = match.worm(1, 1).block;
    block.weapon_power = Fixed::from_raw(5);
    run(match, fire_targeted_in_flight);
    CHECK(match.events.told<WeaponUsed>().size() == 1u);
    CHECK(block.weapon_power == Fixed());
    CHECK(block.weapon == 0u);
}

TEST_CASE("a weapon used in place in flight is put away when its last shot leaves and nothing changed",
          "[worm weapons]") {
    struct Case {
        InPlaceType type;
        std::int32_t version;
        std::int32_t shot_limit;
        bool put_away;
    };

    for (const Case& test :
         {Case{InPlaceType::PROD, 400, 1, true}, Case{InPlaceType::PROD, 400, 2, false},
          Case{InPlaceType::SKIP_GO, 100, 1, true}, Case{InPlaceType::SKIP_GO, 101, 1, false},
          Case{InPlaceType::SURRENDER, 101, 1, false}, Case{InPlaceType::FIRE_PUNCH, 400, 1, false}}) {
        CAPTURE(test.type, test.version, test.shot_limit);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        add_launcher(match);
        arm(match, test.type);
        WormBlock& block = match.worm(1, 1).block;
        block.shot_limit = test.shot_limit;
        run(match, use_in_place_in_flight);
        CHECK((block.weapon == 0u) == test.put_away);
    }
}

TEST_CASE("the Dragon Ball from a jump plays its own sprite", "[worm weapons]") {
    for (const WormState state : {WormState::JUMPING, WormState::FALLING}) {
        TestMatch match({1});
        add_launcher(match);
        arm(match, InPlaceType::DRAGON_BALL);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.animation.glyph = 7;
        run(match, use_in_place_in_flight);
        CHECK((worm.animation.glyph == 384) == (state == WormState::JUMPING));
    }
}

TEST_CASE("a repeated weapon's burst waits 500 ms between its shots", "[worm weapons]") {
    struct Case {
        std::uint32_t count;
        std::int32_t delay;
        std::int32_t delay_after;
        std::int32_t number_after;
    };

    for (const Case& test : {Case{0, 40, 40, 2}, Case{3, 40, 20, 2}, Case{3, 20, 500, 3}}) {
        INFO("count " << test.count << " delay " << test.delay);
        TestMatch match({1});
        arm(match, PlacedType::SINGLE, PlacingMode::DROPPED);
        WormBlock& block = match.worm(1, 1).block;
        block.repeat_count = test.count;
        block.repeat_number = 2;
        block.repeat_delay_ms = test.delay;
        as_worm(match, tick_repeats);
        CHECK(block.repeat_delay_ms == test.delay_after);
        CHECK(block.repeat_number == test.number_after);
    }
}

TEST_CASE("each of a burst's shots fires with the power its placing mode gives", "[worm weapons]") {
    struct Case {
        AimStyle style;
        std::int32_t options;
        std::int32_t power;
    };

    for (const Case& test : {Case{AimStyle::PLACED, 1, 3276}, Case{AimStyle::PLACED, 2, 0x8000},
                             Case{AimStyle::PLACED, 3, 0}, Case{AimStyle::AIMED, 1, 0}}) {
        INFO("aim style " << std::to_underlying(test.style) << " options " << test.options);
        TestMatch match({1});
        WeaponDef& weapon = arm(match, test.style, 0, test.options);
        set_fixed_power(weapon, 50);
        WormBlock& block = match.worm(1, 1).block;
        block.weapon_power = Fixed::from_raw(0x1234);
        block.repeat_count = 4;
        block.repeat_number = 3;
        block.repeat_delay_ms = 20;
        as_worm(match, tick_repeats);
        CHECK(block.weapon_power == Fixed::from_raw(test.power));
        CHECK(block.burst_length == 4);
        CHECK(block.burst_shots == 3);
        CHECK(block.repeat_number == 4);
        // The shot reached its launcher, which this match does not have.
        CHECK_FALSE(match.state.unported.parts.empty());
    }
}

TEST_CASE("once all its shots are out a burst ends and the weapon is put away", "[worm weapons]") {
    TestMatch match({1});
    arm(match, PlacedType::SINGLE, PlacingMode::DROPPED);
    WormBlock& block = match.worm(1, 1).block;
    block.repeat_count = 3;
    block.repeat_number = 4;
    block.repeat_delay_ms = 20;
    as_worm(match, tick_repeats);
    CHECK(block.repeat_count == 0u);
    CHECK(block.repeat_number == 0);
    CHECK(block.repeat_delay_ms == 500);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a burst without its weapon shows a message before logic version 42 and skips a shot from 130",
          "[worm weapons]") {
    struct Case {
        std::int32_t version;
        GameState game_state;
        std::int32_t number_after;
    };

    for (const Case& test : {Case{41, GameState::FAULT, 2}, Case{42, GameState::PLAYING, 2},
                             Case{129, GameState::PLAYING, 2}, Case{130, GameState::PLAYING, 3}}) {
        INFO("logic version " << test.version);
        TestMatch match({1});
        match.state.settings.logic_version = test.version;
        WormBlock& block = match.worm(1, 1).block;
        block.repeat_count = 3;
        block.repeat_number = 2;
        block.repeat_delay_ms = 20;
        as_worm(match, tick_repeats);
        CHECK(match.state.data.random.game_state == test.game_state);
        CHECK(block.repeat_number == test.number_after);
        CHECK(block.burst_length == 3);
    }
}

// ---- the weapons' sounds (docs/design/audio-emit-sites.md, "The worm's weapons") ----

namespace {

using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using Sound = wh::ids::Sound;

constexpr std::uint8_t ACTION_FIELD = 3;
constexpr std::uint8_t VOICE_FIELD = 4;

// A match seed whose first draw on frame 0 has bit 16 as asked.
std::uint32_t seed_with_bit16(bool set) {
    for (std::uint32_t seed = 1;; ++seed) {
        if (((wh::math::MatchRandom(seed).next(0) & 0x10000) != 0) == set) {
            return seed;
        }
    }
}

Sound line_of(SpeechCategory line) { return SpeechLine{.team = 1, .line = line}; }

SoundSlot worm_field(TestMatch& match, std::uint8_t field) { return {.owner = match.worm_id(1, 1), .field = field}; }

bool beeps_at(const SoundStarted& started, Heard from) {
    return started.sound == Sound{EffectSample::WARNING_BEEP} && started.priority == 8 && started.slot == NO_SLOT &&
           started.source.from == from;
}

}  // namespace

TEST_CASE("a charged weapon's worm says FIRE or WATCH THIS by the draw, and the weapon powers up", "[worm weapons]") {
    struct Case {
        AimedType type{};
        bool bit16{};
        SpeechCategory line{};
        std::optional<EffectSample> powering{};
    };

    for (const Case& test :
         {Case{AimedType::THROWN, true, SpeechCategory::FIRE, EffectSample::THROW_POWERUP},
          Case{AimedType::BAZOOKA, false, SpeechCategory::WATCH_THIS, EffectSample::ROCKET_POWERUP},
          Case{AimedType::HOMING_PIGEON, false, SpeechCategory::WATCH_THIS, EffectSample::ROCKET_POWERUP},
          Case{AimedType::MORTAR, false, SpeechCategory::WATCH_THIS, EffectSample::ROCKET_POWERUP},
          Case{AimedType::HOMING_MISSILE, false, SpeechCategory::WATCH_THIS, EffectSample::ROCKET_POWERUP},
          Case{AimedType::UZI, false, SpeechCategory::WATCH_THIS, std::nullopt}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        match.state.data.random.match_random = seed_with_bit16(test.bit16);
        arm(match, test.type, FiringMode::CHARGED);
        send(match, MessageId::FIRE);
        const auto started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == (test.powering ? 2U : 1U));
        CHECK(started[0].sound == line_of(test.line));
        CHECK(started[0].priority == 3);
        CHECK(started[0].slot == worm_field(match, VOICE_FIELD));

        if (test.powering) {
            CHECK(started[1].sound == Sound{*test.powering});
            CHECK(started[1].priority == 3);
            CHECK_FALSE(started[1].loop);
            CHECK(started[1].slot == worm_field(match, ACTION_FIELD));
        }
    }

    // Firing at a fixed speed, the weapon still powers up.
    TestMatch match({1});
    arm(match, AimedType::MORTAR, FiringMode::FIXED_SPEED);
    send(match, MessageId::FIRE);
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == Sound{EffectSample::ROCKET_POWERUP});
}

TEST_CASE("a shot refused for want of a target or a place beeps at the target", "[worm weapons]") {
    TestMatch untargeted({1});
    arm(untargeted, AimStyle::TARGETED);
    untargeted.state.settings.logic_version = 259;
    untargeted.worm(1, 1).block.target_x = Fixed::from_int(40).raw();
    send(untargeted, MessageId::FIRE);
    auto started = untargeted.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    CHECK(started[0].source.x == Fixed::from_int(40));

    TestMatch nowhere({1});
    nowhere.state.settings.logic_version = 47;
    arm(nowhere, InPlaceType::TELEPORT);
    nowhere.worm(1, 1).block.target_direction = 1;
    nowhere.worm(1, 1).block.target_y = Fixed::from_int(1000).raw();
    send(nowhere, MessageId::FIRE);
    started = nowhere.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    CHECK(started[0].source.y == Fixed::from_int(1000));

    // The Bungee is refused without a sound.
    TestMatch bungee({1});
    arm(bungee, InPlaceType::BUNGEE);
    send(bungee, MessageId::FIRE);
    CHECK(bungee.events.told<SoundStarted>().empty());
}

TEST_CASE("a shot's own sound: queued releases, held gun loops", "[worm weapons]") {
    struct Case {
        AimedType type{};
        FiringMode mode{};
        std::optional<EffectSample> queued{};
        std::optional<EffectSample> loop{};
        bool stops_action{};
        // The Flame Thrower's line and loop are its launch's.
        std::size_t launch_sounds{};
    };

    for (const Case& test :
         {Case{AimedType::THROWN, FiringMode::CHARGED, EffectSample::THROW_RELEASE, std::nullopt, true},
          Case{AimedType::BAZOOKA, FiringMode::CHARGED, EffectSample::ROCKET_RELEASE, std::nullopt, true},
          Case{AimedType::HOMING_PIGEON, FiringMode::CHARGED, EffectSample::ROCKET_RELEASE, std::nullopt, true},
          Case{AimedType::MORTAR, FiringMode::CHARGED, EffectSample::ROCKET_RELEASE, std::nullopt, true},
          Case{AimedType::HOMING_MISSILE, FiringMode::CHARGED, EffectSample::ROCKET_RELEASE, std::nullopt, true},
          Case{AimedType::LONGBOW, FiringMode::FIXED_SPEED, EffectSample::LONGBOW_RELEASE, std::nullopt, true},
          Case{AimedType::SHOTGUN, FiringMode::GUNFIRE, EffectSample::SHOTGUN_FIRE, std::nullopt, false},
          Case{AimedType::HANDGUN, FiringMode::GUNFIRE, EffectSample::HANDGUN_FIRE, std::nullopt, false},
          Case{AimedType::UZI, FiringMode::GUNFIRE, std::nullopt, EffectSample::UZI_FIRE, false},
          Case{AimedType::MINIGUN, FiringMode::GUNFIRE, std::nullopt, EffectSample::MINIGUN_FIRE, false},
          Case{AimedType::FLAME_THROWER, FiringMode::STREAM, std::nullopt, std::nullopt, false, 2}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        add_launcher(match);
        arm(match, test.type, test.mode);
        run(match, fire);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == (test.queued ? 1U : 0U));

        if (test.queued) {
            CHECK(queued[0].sound == Sound{*test.queued});
            CHECK(queued[0].priority == 3);
            CHECK(queued[0].source.object == match.worm_id(1, 1));
        }

        const auto started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == (test.loop ? 1U : 0U) + test.launch_sounds);

        if (test.loop) {
            CHECK(started[0].sound == Sound{*test.loop});
            CHECK(started[0].loop);
            CHECK(started[0].unless_held);
            CHECK(started[0].slot == worm_field(match, ACTION_FIELD));
        }

        const auto stopped = match.events.told<SoundStopped>();
        REQUIRE(stopped.size() == (test.stops_action ? 1U : 0U));

        if (test.stops_action) {
            CHECK(stopped[0].slot == worm_field(match, ACTION_FIELD));
        }
    }
}

TEST_CASE("a burst's shots reaching its length clear the camera's boxes", "[worm weapons]") {
    for (const std::int32_t shots : {1, 2}) {
        CAPTURE(shots);
        TestMatch match({1});
        add_launcher(match);
        arm(match, AimedType::BAZOOKA, FiringMode::CHARGED);
        match.worm(1, 1).block.burst_shots = shots;
        match.worm(1, 1).block.burst_length = 2;
        run(match, fire);
        CHECK(match.events.told<CameraFocusReset>().size() == (shots == 2 ? 1U : 0U));
    }
}

TEST_CASE("the fire key looks at the worm, unless it picks a point or lays a bridge", "[worm weapons]") {
    const auto looked_at = [](AimStyle style, bool bridge) {
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED).aim_style = style;

        if (bridge) {
            constexpr auto BRIDGE_KIT = static_cast<std::uint32_t>(Weapon::BRIDGEKIT);
            match.state.setup.weapons[BRIDGE_KIT] = match.state.setup.weapons[match.worm(1, 1).block.weapon];
            match.worm(1, 1).block.weapon = BRIDGE_KIT;
        }

        send(match, MessageId::FIRE);
        const auto& boxes = match.state.transient.camera_focus.by_reason;
        return std::ranges::any_of(boxes, [](const FocusBox& box) { return box.used != 0; });
    };
    CHECK(looked_at(AimStyle::AIMED, false));
    CHECK_FALSE(looked_at(AimStyle::AIMED, true));
    CHECK_FALSE(looked_at(AimStyle::TARGETED, false));
}

TEST_CASE("a placed weapon's worm laughs at the first of its burst", "[worm weapons]") {
    struct Case {
        std::uint32_t count{};
        std::int32_t number{};
        bool laughs{};
    };

    for (const Case& test : {Case{0, 5, true}, Case{3, 1, true}, Case{3, 2, false}}) {
        CAPTURE(test.count, test.number);
        TestMatch match({1});
        add_launcher(match);
        arm(match, PlacedType::SINGLE, PlacingMode::SET_DOWN);
        match.worm(1, 1).block.repeat_count = test.count;
        match.worm(1, 1).block.repeat_number = test.number;
        run(match, fire);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == (test.laughs ? 1U : 0U));

        if (test.laughs) {
            CHECK(queued[0].sound == line_of(SpeechCategory::LAUGH));
        }
    }
}

TEST_CASE("the weapons used in place make their own sounds as they are used", "[worm weapons]") {
    struct Case {
        InPlaceType type{};
        std::optional<Sound> queued{};
        bool loops{};
    };

    for (const Case& test :
         {Case{InPlaceType::BASEBALL_BAT, Sound{EffectSample::BASEBALL_BAT_RELEASE}, false},
          Case{InPlaceType::DRAGON_BALL, Sound{EffectSample{0x2A}}, false},
          Case{InPlaceType::KAMIKAZE, Sound{EffectSample{0x2B}}, false},
          Case{InPlaceType::BLOW_TORCH, std::nullopt, true}, Case{InPlaceType::PROD, std::nullopt, false}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        add_launcher(match);
        WeaponDef& weapon = arm(match, test.type);
        weapon.options = 0x2A;
        change_weapon_settings<KamikazeSettings>(weapon, [](KamikazeSettings& kamikaze) { kamikaze.sound = 0x2B; });
        run(match, fire);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == (test.queued ? 1U : 0U));

        if (test.queued) {
            CHECK(queued[0].sound == *test.queued);
        }

        const auto started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == (test.loops ? 1U : 0U));

        if (test.loops) {
            CHECK(started[0].sound == Sound{EffectSample::BLOW_TORCH});
            CHECK(started[0].unless_held);
        }
    }
}

TEST_CASE("a Teleport sounds as it is used, unless a placement is owed", "[worm weapons]") {
    for (const std::int32_t owed : {0, 1}) {
        CAPTURE(owed);
        TestMatch match({1});
        add_launcher(match);
        arm(match, InPlaceType::TELEPORT);
        match.worm(1, 1).block.placement_owed = owed;
        match.state.settings.logic_version = -2;  // the target is taken as it is
        run(match, fire);
        const auto queued = match.events.told<SoundQueued>();
        const bool sounded = std::ranges::any_of(
            queued, [](const SoundQueued& sound) { return sound.sound == Sound{EffectSample::TELEPORT}; });
        CHECK(sounded == (owed == 0));
    }
}

TEST_CASE("a full charge falling back plays the weapon's power-down", "[worm weapons]") {
    struct Case {
        AimedType type{};
        std::optional<EffectSample> sound{};
    };

    for (const Case& test :
         {Case{AimedType::THROWN, EffectSample::THROW_POWERDOWN},
          Case{AimedType::BAZOOKA, EffectSample::ROCKET_POWERDOWN}, Case{AimedType::UZI, std::nullopt}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        match.state.settings.charge_falls_back = true;
        Worm& worm = charging_at(match, 0xFFFF);
        match.state.setup.weapons[HELD].type = std::to_underlying(test.type);
        run(match, tick_charge);
        REQUIRE(worm.block.weapon_retracting == 1);
        const auto started = match.events.told<SoundStarted>();
        REQUIRE(started.size() == (test.sound ? 1U : 0U));

        if (test.sound) {
            CHECK(started[0].sound == Sound{*test.sound});
            CHECK(started[0].slot == worm_field(match, ACTION_FIELD));
        }
    }
}

TEST_CASE("a targeted shot's worm says INCOMING or ORDERS by the draw", "[worm weapons]") {
    for (const bool bit16 : {true, false}) {
        CAPTURE(bit16);
        TestMatch match({1});
        match.state.data.random.match_random = seed_with_bit16(bit16);
        arm(match, AimStyle::TARGETED);
        start_shot(match, 0);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == line_of(bit16 ? SpeechCategory::INCOMING : SpeechCategory::ORDERS));
        CHECK(queued[0].priority == (bit16 ? 5 : 3));
    }
}

TEST_CASE("the start of a weapon used in place says its line", "[worm weapons]") {
    struct Case {
        InPlaceType type{};
        Sound line{};
    };

    for (const Case& test : {Case{InPlaceType::FIRE_PUNCH, line_of(SpeechCategory::DRAGON_PUNCH)},
                             Case{InPlaceType::DRAGON_BALL, line_of(SpeechCategory::FIRE_BALL)},
                             Case{InPlaceType::KAMIKAZE, line_of(SpeechCategory::KAMIKAZE)},
                             Case{InPlaceType::SUICIDE_BOMBER, line_of(SpeechCategory::KAMIKAZE)}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        arm(match, test.type);
        start_shot(match, 0);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == test.line);
        CHECK(queued[0].priority == 3);
    }

    TestMatch jet_pack({1});
    arm(jet_pack, InPlaceType::JET_PACK);
    start_shot(jet_pack, 0);
    const auto started = jet_pack.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == Sound{EffectSample::JET_PACK_START});
    CHECK(started[0].slot == worm_field(jet_pack, VOICE_FIELD));
}

TEST_CASE("a Teleport's communicator is heard from the worm, or from its target far above", "[worm weapons]") {
    for (const std::int32_t y : {-10000, -9999}) {
        CAPTURE(y);
        TestMatch match({1});
        arm(match, InPlaceType::TELEPORT);
        match.worm(1, 1).entity.block.y = Fixed::from_int(y);
        match.worm(1, 1).block.target_x = Fixed::from_int(77).raw();
        start_shot(match, 0);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == Sound{EffectSample::COMMUNICATOR});
        CHECK(queued[0].source.from == (y == -10000 ? Heard::POINT : Heard::OBJECT));
    }
}

TEST_CASE("a weapon used in place in flight says its line, or the communicator", "[worm weapons]") {
    struct Case {
        InPlaceType type{};
        Sound sound{};
    };

    for (const Case& test : {Case{InPlaceType::FIRE_PUNCH, line_of(SpeechCategory::DRAGON_PUNCH)},
                             Case{InPlaceType::DRAGON_BALL, line_of(SpeechCategory::FIRE_BALL)},
                             Case{InPlaceType::KAMIKAZE, line_of(SpeechCategory::KAMIKAZE)},
                             Case{InPlaceType::SUICIDE_BOMBER, line_of(SpeechCategory::KAMIKAZE)},
                             Case{InPlaceType::TELEPORT, Sound{EffectSample::COMMUNICATOR}}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        add_launcher(match);
        arm(match, test.type);
        match.state.settings.logic_version = -2;
        run(match, use_in_place_in_flight);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE_FALSE(queued.empty());
        CHECK(queued[0].sound == test.sound);
    }
}

TEST_CASE("the fire key beeps at the worm when the weapon in hand does nothing in the air", "[worm weapons]") {
    TestMatch match({1});
    arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::JUMPING);
    send(match, MessageId::FIRE);
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::OBJECT));
    CHECK(started[0].source.object == match.worm_id(1, 1));
}

TEST_CASE("hanging, the fire key beeps for nothing in hand, no target, no place or nothing done", "[worm weapons]") {
    // Nothing in hand beeps at the worm from rules 462.
    for (const std::int32_t version : {462, 461}) {
        CAPTURE(version);
        TestMatch match({1});
        arm(match, AimedType::UZI, FiringMode::FIXED_SPEED);
        match.worm(1, 1).block.weapon = 0;
        match.state.settings.logic_version = version;
        match.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
        send(match, MessageId::FIRE);
        CHECK(match.events.told<SoundStarted>().size() == (version == 462 ? 1U : 0U));
    }

    // A targeted weapon without a target beeps at the target.
    TestMatch untargeted({1});
    arm(untargeted, AimStyle::TARGETED);
    untargeted.state.settings.logic_version = 378;
    untargeted.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    send(untargeted, MessageId::FIRE);
    auto started = untargeted.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    // The Teleport where the worm does not fit beeps at the target.
    TestMatch nowhere({1});
    nowhere.state.settings.logic_version = 47;
    arm(nowhere, InPlaceType::TELEPORT);
    nowhere.worm(1, 1).block.target_y = Fixed::from_int(1000).raw();
    nowhere.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    send(nowhere, MessageId::FIRE);
    started = nowhere.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    // A gun does nothing on the jet pack: a beep at the worm.
    TestMatch gun({1});
    arm(gun, AimedType::UZI, FiringMode::FIXED_SPEED);
    gun.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    send(gun, MessageId::FIRE);
    started = gun.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::OBJECT));
}

TEST_CASE("the shotgun's reload sounds once, at the next firing frame after its wind-up", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::AIMED, 1, 1);
    worm.block.fire_delay = 3;
    worm.block.reload_sound_due = 1;
    run(match, tick_firing);
    run(match, tick_firing);
    const auto queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == Sound{EffectSample::SHOTGUN_RELOAD});
    CHECK(queued[0].priority == 3);
}

TEST_CASE("a Teleport that finds its target gone beeps at the target", "[worm weapons]") {
    TestMatch match({1});
    Worm& worm = firing_with(match, AimStyle::IN_PLACE, 10);
    worm.animation.value = 0x10000;
    worm.block.shots = 1;
    worm.block.target_y = Fixed::from_int(1000).raw();
    run(match, tick_firing);
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    CHECK(started[0].source.y == Fixed::from_int(1000));
}

TEST_CASE("a girder refused at the fire key or when it is about to land beeps at the target", "[worm weapons]") {
    // The fire key: a girder with a handle and no picture does not fit.
    TestMatch refused({1});
    arm(refused, InPlaceType::GIRDER);
    refused.state.settings.logic_version = 47;
    refused.worm(1, 1).block.target_handle = 1;
    refused.worm(1, 1).block.target_x = Fixed::from_int(77).raw();
    send(refused, MessageId::FIRE);
    auto started = refused.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
    CHECK(started[0].source.x == Fixed::from_int(77));
    // Without a handle from rules 33 nothing is asked, and nothing beeps.
    TestMatch free({1});
    arm(free, InPlaceType::GIRDER);
    free.state.settings.logic_version = 47;
    send(free, MessageId::FIRE);
    CHECK(free.events.told<SoundStarted>().empty());

    // From rules 175, asked again before it lands.
    TestMatch taken({1});
    taken.state.settings.logic_version = 175;
    Worm& worm = firing_with(taken, AimStyle::IN_PLACE, 17);
    worm.animation.value = 0x10000;
    worm.block.shots = 1;
    worm.block.target_handle = 1;
    run(taken, tick_firing);
    started = taken.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(beeps_at(started[0], Heard::POINT));
}

TEST_CASE("a worm in every state that can fire would use its weapon on fire", "[worm frame]") {
    for (const WormState state :
         {WormState::AWAITING_SPAWN, WormState::IDLE, WormState::WALKING, WormState::AIMING, WormState::IDLE_BLOCKED,
          WormState::JUMP_WIND_UP, WormState::JUMPING, WormState::LANDING, WormState::FALLING, WormState::STUCK,
          WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE}) {
        CAPTURE(state);
        CHECK(fire_uses_weapon(state));
    }
}
