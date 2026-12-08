// SPDX-License-Identifier: GPL-3.0-or-later
// What a weapon's shot spawns: the projectiles of the charged and thrown
// weapons, the mines set down, the worm's own weapon states and tools, and
// nothing for the modes and types that spawn nothing.
#include <manager/lines.hh>
#include <weapons/launch.hh>
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>
#include <worms/worm_teleport.hh>
#include <worms/worm_tools.hh>

#include <wh/sim/events/camera.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/earthquake.hh>
#include <wh/sim/messages/flash.hh>
#include <wh/sim/messages/rain.hh>
#include <wh/sim/messages/water_rise.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::sim::testing::put_word;

namespace {

// What a launch left: a projectile under the listener, and the notes of
// what it reached that is not ported.
struct Fired {
    bool projectile = false;
    std::vector<std::string_view> notes;
};

// Team 1's worm fires a weapon of `aim_style`, `options` and `type`, with
// the listener the projectiles go under (registry keys (0, 25)) in the match.
Fired fire(AimStyle aim_style, std::int32_t options, std::int32_t type = 0) {
    TestMatch match({1});
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    const ObjectId launcher = match.state.objects.add(match.root, listener);
    WeaponDef weapon{};
    weapon.aim_style = aim_style;
    weapon.options = options;
    weapon.type = type;
    LaunchParams launch{};
    launch.team = 1;
    launch.worm = 1;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, launch); });
    const auto children = match.state.objects.at(launcher).children.slots();
    Fired result;
    result.projectile =
        !children.empty() && std::holds_alternative<Projectile>(match.state.objects.at(children.back()).kind);
    result.notes = match.state.unported.parts;
    // A projectile weighs 7 in the match's weapon load.
    CHECK(match.state.transient.weapon_load == (result.projectile ? 7 : 0));
    return result;
}

}  // namespace

TEST_CASE("a charged weapon of options 3 and a thrown one of options 2 fire a projectile", "[launch]") {
    for (const auto& [aim_style, options] : {std::pair{AimStyle::AIMED, 3}, std::pair{AimStyle::PLACED, 2}}) {
        INFO("aim style " << std::to_underlying(aim_style) << " options " << options);
        const Fired fired = fire(aim_style, options);
        CHECK(fired.projectile);
        CHECK(fired.notes.empty());
    }
}

TEST_CASE("a placed weapon of mode 3 sets a timed charge down from its weapon's four parameter words and the launch",
          "[launch]") {
    TestMatch match({1});
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    const ObjectId launcher = match.state.objects.add(match.root, listener);
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::PLACED;
    weapon.options = std::to_underlying(PlacingMode::TIMED_CHARGE);
    set_weapon_settings(
        weapon, PlacedChargeSettings{
                    .mode = weapon.options,
                    .charge = {.spinning_sprite = 41, .burning_sprite = 42, .gas_strength = 43, .blast_strength = 44}});
    const LaunchParams launch{.team = 2,
                              .worm = 3,
                              .x = wh::math::Fixed::from_int(20),
                              .y = wh::math::Fixed::from_int(-30),
                              .speed_x = wh::math::Fixed::from_raw(5),
                              .speed_y = wh::math::Fixed::from_raw(6),
                              .target_x = wh::math::Fixed::from_raw(7),
                              .target_y = wh::math::Fixed::from_raw(8),
                              .cycle = 9,
                              .bounce = 10,
                              .fuse_ms = 11};
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, launch); });
    const auto children = match.state.objects.at(launcher).children.slots();
    REQUIRE(children.size() == 1);
    const TimedCharge& charge = match.state.objects.get<TimedCharge>(children.back());
    CHECK(charge.block.settings ==
          TimedChargeSettings{.spinning_sprite = 41, .burning_sprite = 42, .gas_strength = 43, .blast_strength = 44});
    CHECK(charge.block.launch == launch);
    CHECK(charge.entity.block.x == launch.x);
    CHECK(charge.entity.block.speed_y == launch.speed_y);
    // It weighs nothing in the weapon load.
    CHECK(match.state.transient.weapon_load == 0);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a timed charge without the projectiles' listener is reported", "[launch]") {
    TestMatch match({1});
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::PLACED;
    weapon.options = std::to_underlying(PlacingMode::TIMED_CHARGE);
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, LaunchParams{}); });
    CHECK(match.state.unported.parts == std::vector<std::string_view>{"a timed charge without its launcher"});
}

TEST_CASE("the Ninja Rope's shot puts its worm in the rope's flight, through state SHOOTING_ROPE", "[launch]") {
    TestMatch match({1});
    WeaponDef rope{};
    rope.aim_style = AimStyle::IN_PLACE;
    rope.type = 6;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, rope, {}); });
    CHECK(state_of(match.worm(1, 1)) == WormState::SHOOTING_ROPE);
}

TEST_CASE("the Teleport, Surrender, Skip Go and the utilities' shots are the worm's own tools", "[launch]") {
    // Each is what calling the tool does, with the turn of team 1 running.
    const auto turn = [] {
        TestMatch match({1, 1});
        match.manager().turn.team = 1;
        match.manager().turn.worm = 1;
        match.team(1).block.has_turn = 1;
        match.worm(1, 1).block.target_x = 0x200000;
        match.worm(1, 1).block.target_y = 0x100000;
        return match;
    };

    for (const std::int32_t type : {10, 13, 14, 19}) {
        CAPTURE(type);
        WeaponDef weapon{};
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = type;
        weapon.parameter = 4;
        TestMatch launched = turn();
        launched.call(launched.worm_id(1, 1),
                      [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, {}); });
        TestMatch called = turn();
        called.call(called.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
            Worm& worm = called.worm(1, 1);

            if (type == 10) {
                teleport(worm, delivery);
            } else if (type == 13) {
                surrender(worm, delivery);
            } else if (type == 14) {
                skip_go(worm, delivery);
            } else {
                use_utility(worm, weapon, called.state);
            }
        });
        CHECK(write_state(launched.state) == write_state(called.state));
        CHECK(launched.events.events.size() == called.events.events.size());
        CHECK(launched.state.unported.parts == called.state.unported.parts);
    }

    // Something did happen: the surrendering team is out.
    TestMatch surrendered = turn();
    WeaponDef white_flag{};
    white_flag.aim_style = AimStyle::IN_PLACE;
    white_flag.type = 13;
    surrendered.call(surrendered.worm_id(1, 1),
                     [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, white_flag, {}); });
    CHECK(surrendered.state.data.teams.teams[0].eliminated == 1U);
}

TEST_CASE("the bungee, the parachute, Select Worm and the types past 24 spawn nothing", "[launch]") {
    for (const std::int32_t type : {7, 12, 15, 25, 0}) {
        CAPTURE(type);
        TestMatch match({1});
        const StateImage before = write_state(match.state);
        WeaponDef weapon{};
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = type;
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, {}); });
        CHECK(write_state(match.state) == before);
    }
}

namespace {

// The Nuclear Bomb (type 16) in team 1's worm's hand: the water rises 30
// pixels, every worm is poisoned by 7.
WeaponDef nuclear_bomb(TestMatch& match) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = 16;
    put_word(weapon, 0x38, 30);
    put_word(weapon, 0x3C, 7);
    constexpr std::uint32_t IN_HAND = 5;
    match.state.setup.weapons[IN_HAND] = weapon;
    match.worm(1, 1).block.weapon = IN_HAND;
    return weapon;
}

void launch(TestMatch& match, const WeaponDef& weapon) {
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        LaunchParams params{};
        params.team = 1;
        params.worm = 1;
        launch_shot(delivery, weapon, params);
    });
}

}  // namespace

TEST_CASE("the Nuclear Bomb settles its worm, which lets the camera go and sets it off", "[launch]") {
    TestMatch match({1});
    const WeaponDef weapon = nuclear_bomb(match);
    match.state.data.frame.water_level = 400;
    EntityBlock& entity = match.worm(1, 1).entity.block;
    entity.x = wh::math::Fixed::from_int(120);
    launch(match, weapon);
    CHECK(state_of(match.worm(1, 1)) == WormState::SETTLING);
    CHECK(match.events.told<CameraHold>() == std::vector{CameraHold{.frames = 0}});
    CHECK(match.state.transient.camera_focus.set.used == 1);
    CHECK(match.state.transient.camera_focus.set.left == wh::math::Fixed::from_int(120));
    CHECK(match.state.transient.camera_focus.set.top == wh::math::Fixed::from_int(400));
    CHECK(match.events.told<WaterRise>() == std::vector{WaterRise{.pixels = 30, .seconds = 8}});
    CHECK(std::ranges::contains(match.events.told<Flash>(), Flash{.seconds = 8}));
    CHECK(match.worm(1, 1).block.poison == 7u);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Nuclear Bomb goes off at once from a worm that keeps control", "[launch]") {
    TestMatch match({1});
    const WeaponDef weapon = nuclear_bomb(match);
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    launch(match, weapon);
    CHECK(state_of(match.worm(1, 1)) == WormState::JET_PACK);
    CHECK(match.events.told<CameraHold>().empty());
    CHECK(match.state.transient.camera_focus.set.used == 0);
    CHECK(match.events.told<WaterRise>().size() == 1);
}

TEST_CASE("the Armageddon rains its weapon, and before logic version 80 shows the map's middle", "[launch]") {
    for (const std::int32_t version : {79, 80}) {
        TestMatch match({1});
        match.state.settings.logic_version = version;
        match.state.setup.map_width = 1000;
        match.state.setup.map_height = 600;
        match.worm(1, 1).block.weapon = 24;
        WeaponDef weapon{};
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = 24;
        launch(match, weapon);
        CAPTURE(version);
        // any_of, not contains: MSVC's STL vectorizes contains for a type with
        // a defaulted ==, and its 16-byte find does not build under clang-cl.
        const Rain rain{.count = 100, .interval_ms = 166, .weapon = Weapon::SUPER_SHEEP, .parameter = 1};
        CHECK(std::ranges::any_of(match.events.told<Rain>(), [&](const Rain& told) { return told == rain; }));
        const FocusBox& set = match.state.transient.camera_focus.set;
        CHECK(set.used == (version < 80 ? 1 : 0));

        if (version < 80) {
            CHECK(set.left == wh::math::Fixed::from_int(500));
        }

        if (version < 80) {
            CHECK(set.top == wh::math::Fixed::from_int(300));
        }
    }
}

TEST_CASE("the Suicide Bomber puts its worm in state SUICIDE_BOMBER", "[launch]") {
    TestMatch match({1});
    for (auto& timing : match.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }

    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SUICIDE_BOMBER);
    launch(match, weapon);
    CHECK(state_of(match.worm(1, 1)) == WormState::SUICIDE_BOMBER);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Earthquake shakes the land for eight seconds against the worm's team", "[launch]") {
    TestMatch match({1, 1});
    match.worm(1, 1).block.team = 2;
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::EARTH_QUAKE);
    launch(match, weapon);
    const ManagerFrameBlock& frame = match.manager().frame;
    CHECK(frame.quake_seconds == 8);
    CHECK(frame.quake_progress == 0);
    CHECK(match.state.data.random.active_team == 2);
    // The manager tells the event once, as it takes the message.
    CHECK(match.events.told<Earthquake>() == std::vector<Earthquake>{Earthquake{.seconds = 8, .active_team = 2}});
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Scales of Justice share the health out, and the worm's team speaks", "[launch]") {
    TestMatch match({1, 1});
    match.state.settings.team_count = 2;
    match.state.settings.alliance_count = 2;
    match.state.settings.roster[1].alliance = 1;
    match.record(1, 1).health = 100;
    match.record(2, 1).health = 20;
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::SCALES);
    launch(match, weapon);
    CHECK(match.record(1, 1).health == 60);
    CHECK(match.record(2, 1).health == 60);
    const auto lines = match.events.told<LineQueued>();
    REQUIRE_FALSE(lines.empty());
    CHECK(lines.back().text.id == SCALES_LIST);
    CHECK(lines.back().line.kind == 23);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("the Armageddon from a worm still firing shows the map's middle at any logic version", "[launch]") {
    TestMatch match({1});
    match.state.settings.logic_version = 500;
    match.state.setup.map_width = 1000;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::FIRING);
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = 24;
    launch(match, weapon);
    CHECK(match.state.transient.camera_focus.set.left == wh::math::Fixed::from_int(500));
}

TEST_CASE("a worm settling with a weapon past the table sets off the empty definition", "[launch]") {
    TestMatch match({1});
    match.worm(1, 1).block.weapon = 999;
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { set_state(match.worm(1, 1), WormState::SETTLING, delivery); });
    CHECK(match.events.told<WaterRise>() == std::vector{WaterRise{.pixels = 0, .seconds = 8}});
}

TEST_CASE("the Fire Punch, the Kamikaze and the Pneumatic Drill put the worm in their states", "[launch]") {
    struct Case {
        InPlaceType type;
        WormState state;
    };

    for (const Case& test :
         {Case{InPlaceType::FIRE_PUNCH, WormState::FIRE_PUNCH}, Case{InPlaceType::KAMIKAZE, WormState::KAMIKAZE},
          Case{InPlaceType::PNEUMATIC_DRILL, WormState::PNEUMATIC_DRILL}}) {
        CAPTURE(test.type);
        TestMatch match({1});
        for (auto& timing : match.state.setup.glyphs) {
            timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
        }

        WeaponDef& weapon = match.state.setup.weapons[5];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(test.type);
        match.worm(1, 1).block.weapon = 5;
        LaunchParams launch{};
        launch.team = 1;
        launch.worm = 1;
        match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, launch); });
        CHECK(state_of(match.worm(1, 1)) == test.state);
    }
}

TEST_CASE("the Freeze tells the manager to freeze the worm's team, and the record counts 14", "[launch]") {
    TestMatch match({1});
    for (auto& timing : match.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }

    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::FREEZE);
    match.record(1, 1).turn_seconds = 3;
    LaunchParams launch{};
    launch.team = 1;
    launch.worm = 1;
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, launch); });
    CHECK(state_of(match.worm(1, 1)) == WormState::SWIMMING);
    CHECK(match.record(1, 1).turn_seconds == 17);
}

TEST_CASE("a mode or type the launcher does not know, the bungee, the parachute and Select Worm spawn nothing",
          "[launch]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t options;
        std::int32_t type;
    };

    for (const Case test :
         {Case{AimStyle::AIMED, 0, 0}, Case{AimStyle::AIMED, 5, 0}, Case{AimStyle::PLACED, 0, 0},
          Case{AimStyle::PLACED, 4, 0}, Case{AimStyle::IN_PLACE, 0, 0}, Case{AimStyle::IN_PLACE, 0, 25},
          Case{AimStyle::IN_PLACE, 0, 7}, Case{AimStyle::IN_PLACE, 0, 12}, Case{AimStyle::IN_PLACE, 0, 15},
          Case{AimStyle::NONE, 3, 0}, Case{static_cast<AimStyle>(5), 3, 0}}) {
        INFO("aim style " << std::to_underlying(test.aim_style) << " options " << test.options << " type "
                          << test.type);
        const Fired fired = fire(test.aim_style, test.options, test.type);
        CHECK_FALSE(fired.projectile);
        CHECK(fired.notes.empty());
    }
}

TEST_CASE("a mine set down takes the weapon's eight parameter words and the launch's eleven", "[launch]") {
    TestMatch match({1});
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    const ObjectId launcher = match.state.objects.add(match.root, listener);
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::PLACED;
    weapon.options = std::to_underlying(PlacingMode::SET_DOWN);
    match.state.settings.max_mines = 8;
    set_weapon_settings(weapon, PlacedMineSettings{.mode = weapon.options,
                                                   .mine = {.trigger_radius = 30,
                                                            .arm_ms = -1,
                                                            .target_layers = 0x40180E,
                                                            .fuse_ms = 5000,
                                                            .unknown_1 = 4,
                                                            .unknown_2 = 5,
                                                            .strength = 75,
                                                            .unknown_3 = 7}});
    const LaunchParams launch{.team = 2,
                              .worm = 3,
                              .x = wh::math::Fixed::from_int(20),
                              .y = wh::math::Fixed::from_int(-30),
                              .speed_x = wh::math::Fixed::from_raw(5),
                              .speed_y = wh::math::Fixed::from_raw(6),
                              .target_x = wh::math::Fixed::from_raw(7),
                              .target_y = wh::math::Fixed::from_raw(8),
                              .cycle = 9,
                              .bounce = 10,
                              .fuse_ms = 11};
    match.call(match.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, launch); });
    const auto children = match.state.objects.at(launcher).children.slots();
    REQUIRE(children.size() == 1);
    const Mine& mine = match.state.objects.get<Mine>(children.back());
    CHECK(mine.block.settings == MineSettings{.trigger_radius = 30,
                                              .arm_ms = -1,
                                              .target_layers = 0x40180E,
                                              .fuse_ms = 5000,
                                              .unknown_1 = 4,
                                              .unknown_2 = 5,
                                              .strength = 75,
                                              .unknown_3 = 7});
    CHECK(mine.block.launch == MineLaunch{.team = 2,
                                          .worm = 3,
                                          .x = launch.x,
                                          .y = launch.y,
                                          .speed_x = launch.speed_x,
                                          .speed_y = launch.speed_y,
                                          .shot = {7, 8, 9, 10, 11}});
    // It stays where it is set down, moving at the launch's speed, and is
    // never a dud; it weighs nothing in the weapon load.
    CHECK(mine.entity.block.x == launch.x);
    CHECK(mine.entity.block.y == launch.y);
    CHECK(mine.entity.block.speed_x == launch.speed_x);
    CHECK(mine.block.never_dud == 1);
    CHECK(match.state.transient.weapon_load == 0);
    CHECK(match.state.unported.parts.empty());
}

TEST_CASE("a mine set down without the projectiles' listener is reported", "[launch]") {
    TestMatch match({1});
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::PLACED;
    weapon.options = std::to_underlying(PlacingMode::SET_DOWN);
    match.call(match.worm_id(1, 1),
               [&](auto&, MatchDelivery& delivery) { launch_shot(delivery, weapon, LaunchParams{}); });
    CHECK(match.state.unported.parts == std::vector<std::string_view>{"a mine without its launcher"});
}

TEST_CASE("a gun's shot is gunfire, no projectile", "[launch]") {
    const Fired fired = fire(AimStyle::AIMED, 2);
    CHECK_FALSE(fired.projectile);
    CHECK(fired.notes.empty());
}

TEST_CASE("the Nuclear Bomb plays the nuclear test's sound and then the flash's, on the screen", "[launch]") {
    TestMatch match({1});
    const WeaponDef weapon = nuclear_bomb(match);
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    launch(match, weapon);
    const auto queued = match.events.told<SoundQueued>();
    REQUIRE(queued.size() == 2);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::INDIAN_ANTHEM});
    CHECK(queued[0].priority == 8);
    CHECK(queued[1].sound == wh::ids::Sound{wh::ids::EffectSample::NUKE_FLASH});
    CHECK(queued[1].priority == 5);

    for (const SoundQueued& sound : queued) {
        CHECK(sound.source.from == Heard::SCREEN);
    }
}

TEST_CASE("the Flame Thrower says its line and starts its loop while the worm's action slot is empty", "[launch]") {
    TestMatch match({1});
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::AIMED;
    weapon.options = std::to_underlying(FiringMode::STREAM);
    launch(match, weapon);
    const ObjectId worm = match.worm_id(1, 1);
    const SoundSlot action{.owner = worm, .field = 3};
    const auto started = match.events.told<SoundStarted>();
    REQUIRE(started.size() == 2);
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::FLAME_THROWER_ATTACK});
    CHECK(started[0].slot == SoundSlot{.owner = worm, .field = 4});
    CHECK(started[0].unless_held_in == action);
    CHECK_FALSE(started[0].unless_held);
    CHECK(started[0].priority == 3);
    CHECK(started[1].sound == wh::ids::Sound{wh::ids::EffectSample::FLAME_THROWER_LOOP});
    CHECK(started[1].slot == action);
    CHECK(started[1].loop);
    CHECK(started[1].unless_held);
    CHECK(started[1].unless_held_in == NO_SLOT);
    CHECK(started[1].volume.raw() == 0x10000);
}
