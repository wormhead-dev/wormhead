// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own frame work: the team panel and its health bars'
// width, the rising water, the rain of projectiles, the earthquake and
// the sky's flash.
#include <manager/manager_frame.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string_view>
#include <type_traits>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::TestMatch;

namespace {

// A match whose manager runs no event: the water's rise, the earthquake and
// the flash wait at a progress of -1.
TestMatch idle_match(std::initializer_list<int> worms_per_team) {
    TestMatch match(worms_per_team);
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_progress = -1;
    frame.quake_progress = -1;
    frame.flash_progress = -1;
    return match;
}

void run_frame_work(TestMatch& match) {
    match.call(match.root, [](auto& object, MatchDelivery& delivery) {
        if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
            manager_frame_work(object, delivery);
        }
    });
}

std::uint32_t after_match_draws(std::uint32_t start, std::uint32_t frame, int draws) {
    wh::math::MatchRandom random(start);

    for (int draw = 0; draw < draws; ++draw) {
        random.next(frame);
    }

    return random.state();
}

// A solid collision mask 64 pixels wide (two whole dwords a row, no padding).
void solid_mask(TestMatch& match, std::int32_t height) {
    CollisionMask& mask = match.state.landscape.mask;
    mask.width = 64;
    mask.height = height;
    mask.stride = 8;
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0xFF);
}

// Every bit of the row set (true) or every bit clear (false).
bool row_is(const TestMatch& match, std::int32_t row, bool solid) {
    const CollisionMask& mask = match.state.landscape.mask;
    const auto start = mask.rows.begin() + static_cast<std::ptrdiff_t>(static_cast<std::size_t>(row) * mask.stride);
    return std::all_of(start, start + static_cast<std::ptrdiff_t>(mask.stride),
                       [solid](std::uint8_t byte) { return byte == (solid ? 0xFF : 0x00); });
}

// The water rising toward where it already is: it stays at `level` and the
// rise only runs its course over `seconds`.
void rise_in_place(TestMatch& match, std::int32_t level, std::int32_t seconds) {
    match.state.data.frame.water_level = level;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_from = level << 16;
    frame.water_rise_to = level << 16;
    frame.water_rise_seconds = seconds;
    frame.water_rise_progress = 0;
}

}  // namespace

TEST_CASE("the team panel slides away once its delay after a key runs out", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.panel_hide_delay = 2;
    frame.panel_target = 0x10000;
    frame.panel_shown = 0x10000;
    run_frame_work(match);
    CHECK(frame.panel_hide_delay == 1);
    CHECK(frame.panel_target == 0x10000);
    CHECK(frame.panel_shown == 0x10000);
    run_frame_work(match);
    CHECK(frame.panel_hide_delay == 0);
    CHECK(frame.panel_target == 0);
    // The slide starts at once.
    CHECK(frame.panel_shown == 0x10000 - 0xCCC);
    run_frame_work(match);
    CHECK(frame.panel_hide_delay == 0);
}

TEST_CASE("the panel slides 0xCCC a frame toward its target and snaps to it when close", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.panel_target = 0x10000;
    run_frame_work(match);
    CHECK(frame.panel_shown == 0xCCC);
    frame.panel_shown = 0x10000 - 0x1999;
    run_frame_work(match);
    CHECK(frame.panel_shown == 0x10000);
}

TEST_CASE("the fullest team's health, with the damage still to show, sets the bars' full width", "[manager frame]") {
    TestMatch match = idle_match({2, 1});
    match.manager().frame.team_count = 2;
    match.record(1, 1).pending_damage = 30;
    match.record(1, 2).health = 50;
    run_frame_work(match);
    // Team 1: 100 + 50 health and 30 damage to show; team 2 has 100.
    CHECK(match.state.data.frame.most_team_health == 180);
    // The width only ever grows.
    match.record(1, 1).pending_damage = 0;
    run_frame_work(match);
    CHECK(match.state.data.frame.most_team_health == 180);
}

TEST_CASE("a beaten team counts only its health, and before logic version 224 nothing", "[manager frame]") {
    const auto most_health = [](std::int32_t version, std::uint32_t eliminated) {
        TestMatch match = idle_match({1});
        match.state.settings.logic_version = version;
        match.manager().frame.team_count = 1;
        match.record(1, 1).pending_damage = 30;
        match.state.data.teams.teams[0].eliminated = eliminated;
        run_frame_work(match);
        return match.state.data.frame.most_team_health;
    };
    CHECK(most_health(224, 0) == 130);
    CHECK(most_health(224, 1) == 100);
    // Before 224 the damage still to show is left out.
    CHECK(most_health(223, 0) == 100);
    CHECK(most_health(223, 1) == 0);
}

TEST_CASE("a queued team reaction is said and cleared", "[manager frame]") {
    TestMatch match = idle_match({1, 1});
    match.state.data.frame.frame = 4;
    match.state.data.random.match_random = 0x55;
    match.state.transient.queued_team_reaction = 2;
    run_frame_work(match);
    CHECK(match.state.transient.queued_team_reaction == 0);
    // One draw picks the line, which joins the board.
    CHECK(match.state.data.random.match_random == after_match_draws(0x55, 4, 1));
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("a passive team's reaction stays queued", "[manager frame]") {
    TestMatch match = idle_match({1, 1});
    match.state.settings.roster[1].passive = 1;
    match.state.data.random.match_random = 0x55;
    match.state.transient.queued_team_reaction = 2;
    run_frame_work(match);
    CHECK(match.state.transient.queued_team_reaction == 2);
    CHECK(match.state.data.random.match_random == 0x55u);
    CHECK(match.state.transient.lines.head == 0u);
}

TEST_CASE("a queued reaction of a team past the roster is noted", "[manager frame]") {
    for (const std::int32_t team : {7, -1}) {
        TestMatch match = idle_match({1});
        match.state.transient.queued_team_reaction = team;
        run_frame_work(match);
        CHECK(noted(match.state, "a queued reaction of a team past the roster"));
        CHECK(match.state.transient.queued_team_reaction == team);
    }
}

TEST_CASE("the rising water wipes each row it covers from the collision mask", "[manager frame]") {
    TestMatch match = idle_match({1});
    solid_mask(match, 100);
    match.state.data.frame.water_level = 100;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_from = 100 << 16;
    frame.water_rise_to = 90 << 16;
    frame.water_rise_seconds = 1;
    // Half way through the rise the surface is at row 95.
    frame.water_rise_progress = 0x8000;
    run_frame_work(match);
    CHECK(match.state.data.frame.water_level == 95);
    CHECK(match.state.world.water.water_level == 95);

    for (std::int32_t row = 95; row < 100; ++row) {
        CHECK(row_is(match, row, false));
    }

    CHECK(row_is(match, 94, true));
    // A fiftieth of the rise a frame for a rise of a second.
    CHECK(frame.water_rise_progress == 0x8000 + 0x10000 / 50);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
}

TEST_CASE("an armed undo saves each row the water covers", "[manager frame]") {
    TestMatch match = idle_match({1});
    solid_mask(match, 100);
    match.state.setup.map_width = 64;
    match.state.setup.map_height = 100;
    match.state.terrain_undo.armed = true;
    match.state.data.frame.water_level = 100;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_from = 100 << 16;
    frame.water_rise_to = 90 << 16;
    frame.water_rise_seconds = 1;
    frame.water_rise_progress = 0x8000;
    run_frame_work(match);
    // Five rows of 64 pixels: each the header, 64 art bytes and 8 bytes of
    // each mask.
    CHECK(match.state.terrain_undo.used == 5 * (24 + 64 + (2 * 8)));
}

TEST_CASE("rows the water passes above the mask's top have nothing to wipe", "[manager frame]") {
    TestMatch match = idle_match({1});
    solid_mask(match, 4);
    match.state.data.frame.water_level = 2;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.water_rise_from = 2 << 16;
    frame.water_rise_to = -(3 << 16);
    frame.water_rise_seconds = 1;
    // The rise's last frame: the surface reaches row -3.
    frame.water_rise_progress = 0xFFFF;
    run_frame_work(match);
    CHECK(match.state.data.frame.water_level == -3);
    CHECK(row_is(match, 0, false));
    CHECK(row_is(match, 1, false));
    CHECK(row_is(match, 2, true));
    CHECK(row_is(match, 3, true));
    // The rise is over.
    CHECK(frame.water_rise_progress == -1);
}

TEST_CASE("the lowest a worm may be is 200 px under the water, at least 808 px under the map's top",
          "[manager frame]") {
    const auto lowest = [](std::int32_t water, std::int32_t map_top) {
        TestMatch match = idle_match({1});
        match.state.setup.map_top = Fixed::from_int(map_top);
        rise_in_place(match, water, 1);
        run_frame_work(match);
        CHECK(match.state.data.frame.water_level == water);
        return match.state.data.frame.lowest_spawn_y;
    };
    CHECK(lowest(95, 0) == 808);
    CHECK(lowest(700, 0) == 900);
    CHECK(lowest(95, -700) == 295);
}

TEST_CASE("from logic version 287 the lowest place stays within 16-bit coordinates", "[manager frame]") {
    const auto lowest = [](std::int32_t version) {
        TestMatch match = idle_match({1});
        match.state.settings.logic_version = version;
        rise_in_place(match, 32600, 1);
        run_frame_work(match);
        return match.state.data.frame.lowest_spawn_y;
    };
    // 0x7FD7 + 40.
    CHECK(lowest(287) == 32767);
    CHECK(lowest(286) == 32800);
}

TEST_CASE("a length whose frames wrap to none is that division too, and a wrapped count is kept", "[manager frame]") {
    // 50 * INT_MIN wraps to 0; 50 * 0x40000000 wraps to INT_MIN, whose
    // quotient is 0.
    constexpr std::int32_t WRAPS_TO_NONE = std::numeric_limits<std::int32_t>::min();
    constexpr std::int32_t WRAPS_NEGATIVE = 0x40000000;
    TestMatch rising = idle_match({1});
    rise_in_place(rising, 500, WRAPS_TO_NONE);
    run_frame_work(rising);
    CHECK(noted(rising.state, "a division WA.exe faults on (the water's rise)"));
    CHECK(rising.manager().frame.water_rise_progress == 0);

    TestMatch wrapped = idle_match({1});
    rise_in_place(wrapped, 500, WRAPS_NEGATIVE);
    run_frame_work(wrapped);
    CHECK_FALSE(noted(wrapped.state, "a division WA.exe faults on (the water's rise)"));
    CHECK(wrapped.manager().frame.water_rise_progress == 0);

    TestMatch quaking = idle_match({1});
    ManagerFrameBlock& quake = quaking.manager().frame;
    quake.quake_progress = 0;
    quake.quake_seconds = WRAPS_TO_NONE;
    run_frame_work(quaking);
    CHECK(noted(quaking.state, "a division WA.exe faults on (the earthquake's length)"));
    CHECK(quake.quake_progress == 0);

    TestMatch flashing = idle_match({1});
    ManagerFrameBlock& flash = flashing.manager().frame;
    flash.flash_progress = 0;
    flash.flash_seconds = WRAPS_TO_NONE;
    run_frame_work(flashing);
    CHECK(noted(flashing.state, "a division WA.exe faults on (the flash's length)"));
    CHECK(flash.flash_progress == 0);
}

TEST_CASE("a rise of no length is the division WA.exe would fault on", "[manager frame]") {
    TestMatch match = idle_match({1});
    rise_in_place(match, 500, 0);
    run_frame_work(match);
    CHECK(noted(match.state, "a division WA.exe faults on (the water's rise)"));
    CHECK(match.manager().frame.water_rise_progress == 0);
    // The lowest place is still worked out first.
    CHECK(match.state.data.frame.lowest_spawn_y == 808);
    CHECK(match.state.data.frame.physics_countdown == 0);
}

namespace {

constexpr Weapon RAIN_WEAPON = Weapon::SHEEP_LAUNCHER;

// An Armageddon's rain of three shots of weapon 5 (its shot settings from its
// options on, shape 3) over a 640 x 400 map, due this frame, with the
// projectiles' launcher and handles to give.
TestMatch raining_match(std::int32_t version = 400) {
    TestMatch match = idle_match({1});
    match.state.settings.logic_version = version;
    EventListener listener{};
    listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
    match.state.objects.add(match.root, listener);

    for (std::uint32_t slot = 0; slot < 8; ++slot) {
        match.state.data.handles.free_slots[slot] = 10 + slot;
    }

    match.state.data.handles.free_slot_count = 8;
    match.state.setup.map_width = 640;
    match.state.setup.map_height = 400;
    match.state.setup.rain_height = 696;
    weapon_def(match.state.setup, RAIN_WEAPON).options = 3;
    ManagerFrameBlock& frame = match.manager().frame;
    frame.rain_parameter = 1;
    frame.rain_left = 3;
    frame.rain_timer_ms = 20;
    frame.rain_interval_ms = 166;
    frame.rain_weapon = RAIN_WEAPON;
    return match;
}

template <typename T>
std::vector<ObjectId> all_of(const TestMatch& match) {
    std::vector<ObjectId> found;

    for (const auto& node : match.state.objects) {
        if (!node.removed && std::holds_alternative<T>(node.kind)) {
            found.push_back(node.id);
        }
    }

    return found;
}

}  // namespace

TEST_CASE("the last shot of a rain ends its hold on the shot that sent it", "[manager frame]") {
    TestMatch match = raining_match();
    match.state.immediate_shots.rain_shot = 4;
    run_frame_work(match);
    CHECK(match.manager().frame.rain_left == 2);
    CHECK(match.state.immediate_shots.rain_shot == 4u);
    match.manager().frame.rain_left = 1;
    match.manager().frame.rain_timer_ms = 20;
    run_frame_work(match);
    CHECK(match.manager().frame.rain_left == 0);
    CHECK(match.state.immediate_shots.rain_shot == 0u);
}

TEST_CASE("a rain drops a shot each interval from above the map, its sound on a draw's sign", "[manager frame]") {
    bool heard = false;
    bool silent = false;

    for (std::uint32_t seed = 0; seed < 8; ++seed) {
        CAPTURE(seed);
        TestMatch match = raining_match();
        match.state.data.random.match_random = seed;
        match.state.data.frame.frame = 7;
        run_frame_work(match);
        wh::math::MatchRandom random(seed);
        const std::uint32_t delay = (random.next(7) & 0xFFFF) % 100;
        const auto start = static_cast<std::int32_t>((random.next(7) & 0xFFFF) % 640);
        const std::int32_t lean = static_cast<std::int32_t>((random.next(7) & 0xFFFF) % 401) - 200;
        const bool sounded = static_cast<std::int32_t>(random.next(7)) >= 0;
        CHECK(match.state.data.random.match_random == random.state());
        const ManagerFrameBlock& frame = match.manager().frame;
        CHECK(frame.rain_left == 2);
        CHECK(frame.rain_timer_ms == 166 + static_cast<std::int32_t>(delay));
        const auto projectiles = all_of<Projectile>(match);
        REQUIRE(projectiles.size() == 1);
        const ProjectileBlock& shot = match.state.objects.get<Projectile>(projectiles[0]).block;
        // 696 pixels up, leaning 696 / 100 pixels per step of the draw, and
        // flying back along it at 20 pixels a frame down.
        const Fixed x = Fixed::from_int(start - (696 * lean) / 100);
        const Fixed y = Fixed::from_int(-696);
        CHECK(shot.shape == 3);
        CHECK(shot.launch.team == 1);
        CHECK(shot.launch.worm == 0);
        CHECK(shot.launch.x == x);
        CHECK(shot.launch.y == y);
        CHECK(shot.launch.speed_x == Fixed::from_raw((lean * 0xA0000) / 100));
        CHECK(shot.launch.speed_y == Fixed::from_int(20));
        CHECK(shot.launch.target_x == Fixed::from_int(320));
        CHECK(shot.launch.target_y == Fixed::from_int(200));
        CHECK(match.events.told<RainPuffed>() == std::vector{RainPuffed{.x = x, .y = y}});
        const auto sounds = match.events.told<SoundQueued>();

        if (sounded) {
            heard = true;
            REQUIRE(sounds.size() == 1);
            CHECK(sounds[0].sound == wh::ids::Sound{wh::ids::EffectSample::ARMAGEDDON});
            CHECK(sounds[0].priority == 8);
            CHECK(sounds[0].source.from == Heard::POINT);
            CHECK(sounds[0].source.x == x);
            CHECK(sounds[0].source.y == y);
        } else {
            silent = true;
            CHECK(sounds.empty());
        }

        // The next frame only counts the time down.
        const std::uint32_t drawn = match.state.data.random.match_random;
        run_frame_work(match);
        CHECK(match.manager().frame.rain_timer_ms == 146 + static_cast<std::int32_t>(delay));
        CHECK(match.manager().frame.rain_left == 2);
        CHECK(match.state.data.random.match_random == drawn);
    }

    CHECK(heard);
    CHECK(silent);
}

TEST_CASE("a rain's shots are its team's from logic version 101", "[manager frame]") {
    for (const std::int32_t version : {101, 100}) {
        CAPTURE(version);
        TestMatch match = raining_match(version);
        run_frame_work(match);
        const auto projectiles = all_of<Projectile>(match);
        REQUIRE(projectiles.size() == 1);
        CHECK(match.state.objects.get<Projectile>(projectiles[0]).block.launch.team == (version >= 101 ? 1 : 0));
    }
}

TEST_CASE("a rain waits for the next interval while the weapons in flight weigh too much", "[manager frame]") {
    for (const std::int32_t version : {59, 60}) {
        CAPTURE(version);
        TestMatch match = raining_match(version);
        match.state.transient.weapon_load = 694;
        run_frame_work(match);
        CHECK(all_of<Projectile>(match).empty());
        CHECK(match.events.told<RainPuffed>().empty());
        CHECK(match.manager().frame.rain_left == 3);
        // Its one draw still sets the next time.
        CHECK(match.state.data.random.match_random == after_match_draws(0, 0, 1));
        wh::math::MatchRandom random(0);
        CHECK(match.manager().frame.rain_timer_ms == 166 + static_cast<std::int32_t>((random.next(0) & 0xFFFF) % 100));
        CHECK(match.state.data.random.game_state == (version < 60 ? GameState::FAULT : GameState::PLAYING));
    }

    TestMatch light = raining_match();
    light.state.transient.weapon_load = 693;
    run_frame_work(light);
    CHECK(all_of<Projectile>(light).size() == 1);
}

TEST_CASE("a rain without its launcher, of a weapon past the table or over no map stops", "[manager frame]") {
    TestMatch unlaunched = idle_match({1});
    ManagerFrameBlock& frame = unlaunched.manager().frame;
    frame.rain_left = 3;
    run_frame_work(unlaunched);
    CHECK(noted(unlaunched.state, "a rain's shot without its launcher"));

    for (const std::int32_t weapon : {-1, static_cast<std::int32_t>(WEAPON_COUNT)}) {
        CAPTURE(weapon);
        TestMatch match = raining_match();
        match.manager().frame.rain_weapon = static_cast<Weapon>(weapon);  // past the table
        run_frame_work(match);
        CHECK(noted(match.state, "a rain of a weapon past the table"));
    }

    TestMatch flat = raining_match();
    flat.state.setup.map_width = 0;
    run_frame_work(flat);
    CHECK(noted(flat.state, "a division WA.exe faults on (the rain's map width)"));
    CHECK(all_of<Projectile>(flat).empty());

    TestMatch dry = idle_match({1});
    run_frame_work(dry);
    CHECK(dry.state.unported.parts.empty());
    CHECK(dry.state.data.random.match_random == 0);
}

TEST_CASE("an earthquake's strength eases toward its rise and fall and shakes resting entities", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.quake_seconds = 2;
    frame.quake_progress = 0;
    run_frame_work(match);
    // At its start the target is 0.2 (13107); the strength moves 3276 toward
    // it and resting entities are shaken by eight times that.
    CHECK(frame.quake_target == Fixed::from_raw(13107));
    CHECK(frame.quake == Fixed::from_raw(3276));
    CHECK(match.state.data.random.quake_shake == 8 * 3276);
    CHECK(frame.quake_progress == 0x10000 / 100);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
}

TEST_CASE("past its middle an earthquake weakens again, and then it is over", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.quake_seconds = 2;
    frame.quake_progress = 0xC000;
    frame.quake = Fixed::from_int(1);
    run_frame_work(match);
    // Twice the distance to the end, 0x8000, over the 0.2.
    CHECK(frame.quake_target == Fixed::from_raw(0x8000 + 13107));
    CHECK(frame.quake == Fixed::from_raw(0x10000 - 3276));
    frame.quake_progress = 0x10000 - 100;
    run_frame_work(match);
    CHECK(frame.quake_target == Fixed::from_raw(200 + 13107));
    CHECK(frame.quake_progress == -1);
}

TEST_CASE("after an earthquake its strength eases back to nothing", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.quake = Fixed::from_raw(5000);
    frame.quake_target = Fixed::from_raw(13107);
    run_frame_work(match);
    CHECK(frame.quake_target == Fixed{});
    CHECK(frame.quake == Fixed::from_raw(5000 - 3276));
    run_frame_work(match);
    // Never below nothing.
    CHECK(frame.quake == Fixed{});
    CHECK(match.state.data.random.quake_shake == 0);
    // Nothing keeps the physics running.
    CHECK(match.state.data.frame.physics_countdown == 0);
}

TEST_CASE("an earthquake's strength stops at 1, and within a step under its target stays put", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.quake_seconds = 2;
    frame.quake_progress = 0x8000;
    frame.quake = Fixed::from_raw(0x10000 - 100);
    run_frame_work(match);
    // At its middle the target is 1.2.
    CHECK(frame.quake_target == Fixed::from_raw(0x10000 + 13107));
    CHECK(frame.quake == Fixed::from_int(1));
    // A step up overshoots the target and the step back down undoes it.
    frame.quake_progress = 0;
    frame.quake = Fixed::from_raw(13107 - 100);
    run_frame_work(match);
    CHECK(frame.quake == Fixed::from_raw(13107 - 100));
}

TEST_CASE("an earthquake of no length is the division WA.exe would fault on", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.quake_progress = 0;
    frame.quake = Fixed::from_raw(100);
    run_frame_work(match);
    CHECK(noted(match.state, "a division WA.exe faults on (the earthquake's length)"));
    // The physics was kept running and the target set before the fault; the
    // strength did not move.
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(frame.quake_target == Fixed::from_raw(13107));
    CHECK(frame.quake == Fixed::from_raw(100));
    CHECK(frame.quake_progress == 0);
    CHECK(match.state.data.random.quake_shake == 0);
}

TEST_CASE("the sky's flash brightens toward its rise and fall, and then it is over", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.flash_seconds = 1;
    frame.flash_progress = 0x8000;
    run_frame_work(match);
    CHECK(frame.flash_target == 0x10000 + 13107);
    CHECK(frame.flash == 3276);
    CHECK(frame.flash_progress == 0x8000 + 0x10000 / 50);
    CHECK(match.state.data.frame.physics_countdown == 12);
    frame.flash_progress = 0x10000 - 1;
    run_frame_work(match);
    CHECK(frame.flash_target == 2 + 13107);
    CHECK(frame.flash == 2 * 3276);
    CHECK(frame.flash_progress == -1);
}

TEST_CASE("after the flash the sky darkens back", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.flash = 0x10000;
    frame.flash_target = 5;
    run_frame_work(match);
    CHECK(frame.flash_target == 0);
    CHECK(frame.flash == 0x10000 - 3276);
    CHECK(match.state.data.frame.physics_countdown == 0);
}

TEST_CASE("a flash of no length is the division WA.exe would fault on", "[manager frame]") {
    TestMatch match = idle_match({1});
    ManagerFrameBlock& frame = match.manager().frame;
    frame.flash_progress = 0;
    frame.flash = 7;
    run_frame_work(match);
    CHECK(noted(match.state, "a division WA.exe faults on (the flash's length)"));
    CHECK(frame.flash_target == 13107);
    CHECK(frame.flash == 7);
    CHECK(frame.flash_progress == 0);
    CHECK(match.state.data.frame.physics_countdown == 12);
}
