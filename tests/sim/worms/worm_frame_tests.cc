// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's frame (message FRAME, worm_frame.cc): its displays and timers, its
// keys and its walk, the work of the state it is in, and whether the match's
// physics keeps running.
#include <manager/manager_sound.hh>
#include <worms/worm.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>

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
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

// The collision shape the tests give every worm: a single pixel at its
// position.
constexpr std::uint32_t PIXEL_SHAPE = 3;

// One team of one worm, standing at (130, 500) on a map 1000 pixels wide.
TestMatch one_worm() {
    TestMatch match({1});
    match.state.setup.map_width = 1000;
    match.state.setup.map_right = Fixed::from_int(1000);
    return match;
}

// Message FRAME for the worm.
void run_frame(TestMatch& match) { match.deliver(match.worm_id(1, 1), Message{.id = MessageId::FRAME}); }

bool noted(const TestMatch& match, std::string_view part) {
    return std::ranges::find(match.state.unported.parts, part) != match.state.unported.parts.end();
}

// The worm's body shows `glyph` at `value` without moving on: the frame's
// advance leaves it where it is, and a value set on it sticks.
void show(Worm& worm, std::int32_t glyph, std::int32_t value = 0) {
    worm.animation = {};
    worm.animation.glyph = glyph;
    worm.animation.value = value;
    worm.animation.divisor = 1;
}

// Still sprites the game data times: queued, each plays at once.
void time_sprites(TestMatch& match, std::initializer_list<std::int32_t> glyphs) {
    for (const std::int32_t glyph : glyphs) {
        match.state.setup.glyphs[static_cast<std::size_t>(glyph)] = GlyphTiming{.speed = 0, .wraps = 0, .divisor = 1};
    }
}

// A landscape `width` by `height` pixels, empty until filled; every worm
// becomes a single pixel that collides with it and nothing else.
void make_landscape(TestMatch& match, std::int32_t width, std::int32_t height) {
    CollisionMask& mask = match.state.landscape.mask;
    mask.width = width;
    mask.height = height;
    mask.stride = static_cast<std::size_t>((width + 31) / 32) * 4;
    mask.rows.assign(mask.stride * static_cast<std::size_t>(height), 0);
    CollisionShape landscape;
    landscape.landscape = true;
    match.state.setup.shapes[LANDSCAPE_SHAPE] = landscape;
    CollisionShape pixel;
    pixel.mask = {.width = 1, .height = 1, .stride = 4, .rows = {1, 0, 0, 0}};
    match.state.setup.shapes[PIXEL_SHAPE] = pixel;
    match.state.objects.get<LandscapeEntity>(match.landscape).entity.block.targetable = 1;

    for (const auto& team : match.worms) {
        for (const ObjectId id : team) {
            EntityBlock& entity = match.state.objects.get<Worm>(id).entity.block;
            entity.shape = PIXEL_SHAPE;
            entity.collides_with = layer_bit(Layer::LANDSCAPE);
        }
    }
}

// The pixels from (left, top) up to but not including (right, bottom) turn
// solid.
void fill(TestMatch& match, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom) {
    CollisionMask& mask = match.state.landscape.mask;

    for (std::int32_t y = top; y < bottom; ++y) {
        for (std::int32_t x = left; x < right; ++x) {
            mask.rows[static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8)] |=
                static_cast<std::uint8_t>(1u << (x % 8));
        }
    }
}

// A worm standing on flat ground, 256 pixels wide, its surface the row
// under the worm.
TestMatch on_ground() {
    TestMatch match = one_worm();
    make_landscape(match, 256, 600);
    fill(match, 0, 501, 256, 600);
    return match;
}

// The text a worm's figure holds, up to its terminating zero.
std::string text(std::span<const std::uint8_t> bytes) {
    std::string result;

    for (const std::uint8_t byte : bytes) {
        if (byte == 0) {
            break;
        }

        result.push_back(static_cast<char>(byte));
    }

    return result;
}

bool removed(TestMatch& match, ObjectId id) { return match.state.objects.at(id).removed; }

std::size_t gravestones(TestMatch& match) {
    std::size_t count = 0;

    for (const auto& node : match.state.objects) {
        if (!node.removed && std::holds_alternative<Gravestone>(node.kind)) {
            ++count;
        }
    }

    return count;
}

Fixed pixels(std::int32_t whole, std::int32_t fraction) { return Fixed::from_raw(whole * 0x10000 + fraction); }

}  // namespace

// --- The displays and timers ---

TEST_CASE("the health shown eases a tenth of the way to the worm's health", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    run_frame(match);
    CHECK(worm.block.health_target == 100 * 0x10000);
    // 100 * 6553 raw: just under ten.
    CHECK(worm.block.shown_health == Fixed::from_raw(655300));
    CHECK(text(worm.block.health_text) == "9");

    // Within a pixel it lands on the health.
    worm.block.shown_health = pixels(99, 0x8000);
    run_frame(match);
    CHECK(worm.block.shown_health == Fixed::from_int(100));
    CHECK(text(worm.block.health_text) == "100");
}

TEST_CASE("the health figure stops at 9999 either way", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    match.record(1, 1).health = 20000;
    worm.block.shown_health = Fixed::from_int(19000);
    run_frame(match);
    // 20000 * 6553 + 19000 * 58982 raw: a little over 19099.
    CHECK(worm.block.shown_health == Fixed::from_raw(1251718000));
    CHECK(text(worm.block.health_text) == "9999");

    // A figure below zero compares as unsigned, past 9999: even -1 shows as
    // -9999.
    match.record(1, 1).health = -5;
    worm.block.health_target = -5 * 0x10000;
    worm.block.shown_health = Fixed();
    run_frame(match);
    CHECK(worm.block.shown_health == Fixed::from_raw(-32765));
    CHECK(text(worm.block.health_text) == "-9999");
}

TEST_CASE("while the damage figure shows the physics runs, until the figure has risen", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.block.health_popup_active = 1;
    worm.block.health_popup_progress = 0xFC00;
    run_frame(match);
    CHECK(worm.block.health_popup_progress == 0xFF95);
    CHECK(worm.block.health_popup_active == 1);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(match.state.transient.lose_control_timer == 12);
    // The health is not looked at meanwhile.
    CHECK(worm.block.health_target == 0);

    run_frame(match);
    CHECK(worm.block.health_popup_progress == 0);
    CHECK(worm.block.health_popup_active == 0);

    // A countdown held below -12 stays where it is.
    worm.block.health_popup_active = 1;
    match.state.data.frame.physics_countdown = -13;
    match.state.transient.lose_control_timer = -13;
    run_frame(match);
    CHECK(match.state.data.frame.physics_countdown == -13);
    CHECK(match.state.transient.lose_control_timer == -13);
}

TEST_CASE("a flung worm's widest and highest flights past the map are recorded", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    EntityBlock& entity = worm.entity.block;
    const WormRecord& record = match.record(1, 1);
    // A force moved it: it is physically active.
    entity.accelerated = 1;
    entity.x = Fixed::from_int(1030);
    run_frame(match);
    CHECK(record.widest_flight == 30);
    entity.x = Fixed::from_int(-20);
    run_frame(match);
    CHECK(record.widest_flight == 30);
    entity.x = Fixed::from_int(-50);
    run_frame(match);
    CHECK(record.widest_flight == 50);
    entity.x = Fixed::from_int(1010);
    run_frame(match);
    CHECK(record.widest_flight == 50);

    entity.x = Fixed::from_int(500);
    entity.y = Fixed::from_int(-40);
    run_frame(match);
    CHECK(record.highest_flight == 40);
    entity.y = Fixed::from_int(-10);
    run_frame(match);
    CHECK(record.highest_flight == 40);
    CHECK(record.widest_flight == 50);

    // At rest nothing counts.
    entity.accelerated = 0;
    entity.x = Fixed::from_int(-100);
    entity.y = Fixed::from_int(-100);
    run_frame(match);
    CHECK(record.widest_flight == 50);
    CHECK(record.highest_flight == 40);
}

TEST_CASE("an out-of-health worm puts its weapon away", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 5;
    run_frame(match);
    CHECK(worm.block.weapon == 5u);

    match.record(1, 1).health = 0;
    worm.block.shots = 2;
    worm.block.shot_limit = 3;
    worm.block.repeat_count = 1;
    run_frame(match);
    CHECK(worm.block.weapon == 0u);
    CHECK(worm.block.shots == 0);
    CHECK(worm.block.shot_limit == 0);
    CHECK(worm.block.repeat_count == 0u);
}

TEST_CASE("the record counts the turn's seconds while the worm lives and its team plays", "[worm frame]") {
    TestMatch match = one_worm();
    WormRecord& record = match.record(1, 1);
    match.state.data.frame.turn_time_ms = 12345;
    run_frame(match);
    CHECK(record.alive_until_second == 12);

    match.state.data.frame.turn_time_ms = 20000;
    match.state.data.teams.teams[0].eliminated = 1;
    run_frame(match);
    CHECK(record.alive_until_second == 12);

    match.state.data.teams.teams[0].eliminated = 0;
    record.health = 0;
    run_frame(match);
    CHECK(record.alive_until_second == 12);
}

TEST_CASE("walking and running dust come round past 1.0 while their rates run down", "[worm frame]") {
    TestMatch match = one_worm();
    WormBlock& block = match.worm(1, 1).block;
    block.walk_dust = 0xF000;
    block.walk_dust_rate = 0x8000;
    block.run_dust = 0xF000;
    block.run_dust_rate = 0x4000;
    run_frame(match);
    // A quarter of the walking rate and half the running one are added.
    CHECK(block.walk_dust == 0x1000);
    CHECK(block.walk_dust_rate == 0x8000 - 6553);
    CHECK(block.run_dust == 0x1000);
    CHECK(block.run_dust_rate == 0x4000 - 3276);
    // A puff each, at the worm's feet, the walking one with its rate.
    const Worm& worm = match.worm(1, 1);
    const std::vector<DustPuffed> puffs = match.events.told<DustPuffed>();
    REQUIRE(puffs.size() == 2);
    CHECK(puffs[0] == DustPuffed{.running = false, .x = worm.entity.block.x, .y = worm.entity.block.y, .rate = 0x8000});
    CHECK(puffs[1].running);
    CHECK(puffs[1].rate == 0x4000);

    block.walk_dust_rate = 100;
    block.run_dust_rate = 100;
    run_frame(match);
    CHECK(block.walk_dust_rate == 0);
    CHECK(block.run_dust_rate == 0);
}

TEST_CASE("a worm whose impulses are halved raises no dust", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.halve_impulse = 1;
    worm.block.walk_dust = 0x5000;
    worm.block.walk_dust_rate = 0x8000;
    worm.block.run_dust = 0x5000;
    worm.block.run_dust_rate = 0x4000;
    run_frame(match);
    CHECK(worm.block.walk_dust == 0);
    CHECK(worm.block.run_dust == 0);
    // The rates wait.
    CHECK(worm.block.walk_dust_rate == 0x8000);
    CHECK(worm.block.run_dust_rate == 0x4000);
}

TEST_CASE("a drowning worm lets a bubble go each time its spray passes 1.0", "[worm frame]") {
    for (const std::int32_t facing : {-1, 1}) {
        CAPTURE(facing);
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::DROWNING);
        worm.entity.block.speed_y = Fixed::from_raw(0x8000);  // still sinking
        worm.block.facing = facing;
        worm.block.splash_spray = 0xC000;
        match.state.data.frame.water_level = 9;
        run_frame(match);
        CHECK(worm.block.splash_spray == 0);
        // Each bubble draws once from the second generator; it starts 3
        // pixels the way the worm faces and 5 up, moving 3 pixels that way.
        CHECK(match.state.data.random.secondary_random == wh::math::Lcg(0).next());
        const Fixed ahead = Fixed::from_int(3 * facing);
        CHECK(match.events.told<BubbleReleased>() ==
              std::vector{BubbleReleased{.x = worm.entity.block.x + ahead,
                                         .y = worm.entity.block.y - Fixed::from_int(5),
                                         .speed_x = ahead,
                                         .sizing = BubbleSizing::LOW_QUARTER,
                                         .water_line = 9,
                                         .secondary_random = 0}});
    }

    // A worm going off the side sprays too; others do not.
    TestMatch side = one_worm();
    Worm& off = side.worm(1, 1);
    off.entity.block.state = std::to_underlying(WormState::OFF_SIDE);
    run_frame(side);
    CHECK(off.block.splash_spray == 0x4000);
    TestMatch dry = one_worm();
    run_frame(dry);
    CHECK(dry.worm(1, 1).block.splash_spray == 0);
}

TEST_CASE("the shown aim eases toward the aim while the worm shows its weapon", "[worm frame]") {
    TestMatch aim = one_worm();
    WormBlock& block = aim.worm(1, 1).block;
    block.aim_shown = 1;
    block.aim_angle = 0x8000;
    run_frame(aim);
    // Without a weapon nothing eases.
    CHECK(block.aim_ease_ramp == 0);
    CHECK(block.shown_aim_angle == 0);
    block.weapon = 5;
    run_frame(aim);
    // A fifth of the way a frame: the ramp toward 1.0, the shown aim toward
    // the aim.
    CHECK(block.aim_ease_ramp == 0x3333);
    CHECK(block.shown_aim_angle == (Fixed::from_raw(0x8000) * Fixed::from_raw(0x3333)).raw());
}

TEST_CASE("weapon work wh-sim has not ported is reported", "[worm frame]") {
    // A rope that may fly no further falls.
    TestMatch weapon_move = one_worm();
    weapon_move.worm(1, 1).block.rope_flying = 1;
    run_frame(weapon_move);
    CHECK(weapon_move.worm(1, 1).block.rope_flying == 0);
}

TEST_CASE("an armed position lock fills toward 0.7, a holding one to 1.0 and lets go", "[worm frame]") {
    TestMatch match = one_worm();
    WormBlock& block = match.worm(1, 1).block;
    block.position_lock_state = PositionLock::ARMED;
    run_frame(match);
    CHECK(block.position_lock_progress == 1310);
    block.position_lock_progress = 45875;
    run_frame(match);
    CHECK(block.position_lock_progress == 45875);
    CHECK(block.position_lock_state == PositionLock::ARMED);

    block.position_lock_state = PositionLock::HOLDING;
    run_frame(match);
    CHECK(block.position_lock_progress == 45875 + 1310);
    block.position_lock_progress = 0x10000;
    run_frame(match);
    CHECK(block.position_lock_state == PositionLock::OFF);
    CHECK(block.position_lock_progress == 0x10000);
}

TEST_CASE("a batted worm more than 128 pixels off the map is a home run, said and counted", "[worm frame]") {
    for (const std::int32_t x : {-129, 1129, -128, 1128}) {
        CAPTURE(x);
        TestMatch match = one_worm();
        match.manager().turn.last_team = 1;
        match.manager().turn.last_worm = 1;
        Worm& worm = match.worm(1, 1);
        worm.block.batted = 1;
        worm.entity.block.x = Fixed::from_int(x);
        const std::uint32_t random = match.state.data.random.match_random;
        run_frame(match);
        const bool home_run = x == -129 || x == 1129;
        CHECK(worm.block.batted == (home_run ? 0u : 1u));
        CHECK(match.record(1, 1).home_runs == (home_run ? 1u : 0u));

        if (home_run) {
            CHECK(match.state.data.random.match_random != random);
        }
    }
}

TEST_CASE("a home run plays the jingle on the screen at priority 3 in the match's slot", "[worm frame]") {
    for (const std::int32_t x : {-129, -128}) {
        CAPTURE(x);
        TestMatch match = one_worm();
        match.manager().turn.last_team = 1;
        match.manager().turn.last_worm = 1;
        Worm& worm = match.worm(1, 1);
        worm.block.batted = 1;
        worm.entity.block.x = Fixed::from_int(x);
        run_frame(match);
        const SoundSlot slot = manager_slot(match.state.objects.root(), ManagerSound::HOME_RUN);
        // Every worm's frame lets go of the jingle once it has played.
        const std::vector<SoundSlotReleased> released = match.events.told<SoundSlotReleased>();
        CHECK(std::ranges::count(released, SoundSlotReleased{.slot = slot}) == 1);
        std::vector<SoundStarted> jingles;
        std::ranges::copy_if(match.events.told<SoundStarted>(), std::back_inserter(jingles),
                             [](const SoundStarted& sound) {
                                 return sound.sound == wh::ids::Sound{wh::ids::EffectSample::BASEBALL_BAT_JINGLE};
                             });

        if (x == -128) {
            CHECK(jingles.empty());
            continue;
        }

        REQUIRE(jingles.size() == 1);
        CHECK_FALSE(jingles[0].loop);
        CHECK(jingles[0].priority == 3);
        CHECK(jingles[0].volume == Fixed::from_int(1));
        CHECK(jingles[0].source.from == Heard::SCREEN);
        CHECK(jingles[0].slot == slot);
    }
}

// --- The crate pickup scan ---

namespace {

// Whether the crate pickup scan is still pending after a frame of the worm
// in `state`, which `prepare` sets up further.
template <typename Prepare>
bool scan_goes_on(WormState state, Prepare prepare) {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.block.pickup_scan_pending = 1;
    prepare(match, worm);
    run_frame(match);
    return worm.block.pickup_scan_pending != 0;
}

// Falling or sinking half a pixel a frame: not coming to rest this frame.
void set_moving(Worm& worm) { worm.entity.block.speed_y = Fixed::from_raw(0x8000); }

}  // namespace

TEST_CASE("a worm with its turn scans for crates until it is hurt", "[worm frame]") {
    CHECK(scan_goes_on(WormState::IDLE, [](TestMatch&, Worm& worm) { worm.block.has_turn = 1; }));
    CHECK_FALSE(scan_goes_on(WormState::IDLE, [](TestMatch&, Worm& worm) {
        worm.block.has_turn = 1;
        worm.block.damage_taken = 5;
    }));
}

TEST_CASE("after its turn a worm scans for crates only while it is on the move", "[worm frame]") {
    const auto still = [](TestMatch&, Worm&) {};
    const auto moving = [](TestMatch&, Worm& worm) { set_moving(worm); };
    CHECK_FALSE(scan_goes_on(WormState::IDLE, still));
    CHECK_FALSE(scan_goes_on(WormState::IDLE_BLOCKED, still));
    CHECK(scan_goes_on(WormState::FALLING, moving));
    // From logic version 315 a swimming worm stops once it is still.
    CHECK_FALSE(scan_goes_on(WormState::SWIMMING, still));
    CHECK(scan_goes_on(WormState::SWIMMING, moving));
    CHECK(scan_goes_on(WormState::SWIMMING, [](TestMatch& match, Worm&) { match.state.settings.logic_version = 314; }));
}

TEST_CASE("a hurt worm stops scanning for crates unless older peers let it go on", "[worm frame]") {
    CHECK_FALSE(scan_goes_on(WormState::FALLING, [](TestMatch&, Worm& worm) {
        set_moving(worm);
        worm.block.damage_taken = 3;
    }));
    CHECK(scan_goes_on(WormState::FALLING, [](TestMatch& match, Worm& worm) {
        set_moving(worm);
        worm.block.damage_taken = 3;
        match.state.setup.pickups_after_damage = 1;
    }));
}

TEST_CASE("under control rules 10 a worm scans on a flying jet pack but never on a rope", "[worm frame]") {
    const auto still = [](TestMatch& match, Worm&) { match.state.setup.control_rules = 10; };
    const auto moving = [](TestMatch& match, Worm& worm) {
        match.state.setup.control_rules = 10;
        set_moving(worm);
    };
    CHECK(scan_goes_on(WormState::JET_PACK, moving));
    CHECK_FALSE(scan_goes_on(WormState::JET_PACK, still));
    CHECK_FALSE(scan_goes_on(WormState::NINJA_ROPE, moving));
    CHECK_FALSE(scan_goes_on(WormState::BUNGEE, moving));
    CHECK(scan_goes_on(WormState::FALLING, moving));
}

// --- A worm idle with its turn ---

namespace {

// A worm with its turn and a weapon, idle for 24 frames.
TestMatch idle_with_turn() {
    TestMatch match = one_worm();
    WormBlock& block = match.worm(1, 1).block;
    block.has_turn = 1;
    block.active = 1;
    block.weapon = 5;
    block.idle_ticks = 24;
    return match;
}

}  // namespace

TEST_CASE("a worm idle with its turn for 25 frames takes its weapon up again", "[worm frame]") {
    TestMatch match = idle_with_turn();
    Worm& worm = match.worm(1, 1);
    worm.block.idle_ticks = 23;
    run_frame(match);
    CHECK(worm.block.idle_ticks == 24);
    CHECK(state_of(worm) == WormState::IDLE);
    run_frame(match);
    CHECK(worm.block.idle_ticks == 25);
    CHECK(state_of(worm) == WormState::AIMING);

    TestMatch blocked = idle_with_turn();
    blocked.worm(1, 1).entity.block.state = std::to_underlying(WormState::IDLE_BLOCKED);
    run_frame(blocked);
    CHECK(state_of(blocked.worm(1, 1)) == WormState::AIMING);
}

TEST_CASE("only an active worm with a weapon, standing idle, is unstuck", "[worm frame]") {
    TestMatch unarmed = idle_with_turn();
    unarmed.worm(1, 1).block.weapon = 0;
    run_frame(unarmed);
    CHECK(state_of(unarmed.worm(1, 1)) == WormState::IDLE);

    TestMatch inactive = idle_with_turn();
    inactive.worm(1, 1).block.active = 0;
    run_frame(inactive);
    CHECK(state_of(inactive.worm(1, 1)) == WormState::IDLE);

    TestMatch wedged = idle_with_turn();
    wedged.worm(1, 1).entity.block.state = std::to_underlying(WormState::STUCK);
    run_frame(wedged);
    CHECK(wedged.worm(1, 1).block.idle_ticks == 25);
    CHECK(state_of(wedged.worm(1, 1)) == WormState::STUCK);
}

TEST_CASE("a worm holding a weapon used at once of type 7 or 12 is not unstuck", "[worm frame]") {
    for (const std::int32_t type : {7, 12}) {
        TestMatch match = idle_with_turn();
        match.state.setup.weapons[5].aim_style = AimStyle::IN_PLACE;
        match.state.setup.weapons[5].type = type;
        run_frame(match);
        CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
    }

    TestMatch other = idle_with_turn();
    other.state.setup.weapons[5].aim_style = AimStyle::IN_PLACE;
    other.state.setup.weapons[5].type = 5;
    run_frame(other);
    CHECK(state_of(other.worm(1, 1)) == WormState::AIMING);

    // A weapon past the table reads the table's first entry.
    TestMatch past = idle_with_turn();
    past.worm(1, 1).block.weapon = 200;
    past.state.setup.weapons[0].aim_style = AimStyle::IN_PLACE;
    past.state.setup.weapons[0].type = 7;
    run_frame(past);
    CHECK(state_of(past.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("a worm ending its turn, still in it, or moving counts no idle frames", "[worm frame]") {
    TestMatch ending = idle_with_turn();
    ending.worm(1, 1).block.turn_ending = 1;
    run_frame(ending);
    CHECK(ending.worm(1, 1).block.idle_ticks == 24);

    TestMatch running = idle_with_turn();
    running.record(1, 1).turn_running = 1;
    run_frame(running);
    CHECK(running.worm(1, 1).block.idle_ticks == 24);

    TestMatch moving = idle_with_turn();
    moving.worm(1, 1).entity.block.accelerated = 1;
    run_frame(moving);
    CHECK(moving.worm(1, 1).block.idle_ticks == 24);
}

// --- The keys and the walk ---

TEST_CASE("a worm walks along flat ground, half a pixel with its first step", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    const WormBlock& block = worm.block;
    worm.block.facing = -1;
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK(worm.entity.block.x == pixels(130, 0x8000));
    CHECK(worm.entity.block.y == Fixed::from_int(500));
    CHECK(block.walk_direction == 1);
    CHECK(block.facing == 1);
    CHECK(block.walk_start_x == 130 * 0x10000);
    CHECK(block.walked == 0x8000);
    CHECK(block.walk_cycle == -1);
    // The keys are the frame's only.
    CHECK(block.right_held == 0u);
    // At rest after its step it measured the flat ground under it.
    CHECK(block.probe_ground == 0u);
    CHECK(block.ground_slope == 0);
}

TEST_CASE("a walk takes its steps from the walk animation's phase", "[worm frame]") {
    TestMatch match = on_ground();
    time_sprites(match, {137});
    Worm& worm = match.worm(1, 1);

    for (int frame = 0; frame < 3; ++frame) {
        worm.block.right_held = 1;
        run_frame(match);
    }

    // Each step is measured from where the walk's cycle began. The first
    // frame's half pixel starts the animation; in the second the phase still
    // asks for half a pixel from the start, where the worm already is, and
    // the cycle's start moves up to it; the third takes it half a pixel on.
    CHECK(worm.entity.block.x == Fixed::from_int(131));
    CHECK(worm.block.walked == 0x10000);
    CHECK(worm.block.walk_phase == 2u * 3932u);
    CHECK(worm.animation.value == 2 * 3932);
    CHECK(worm.block.walk_cycle == 0);
    CHECK(worm.block.walk_start_x == pixels(130, 0x8000).raw());
}

TEST_CASE("a worm turning back starts its walk again", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    block.walk_speed = 0x10000;
    block.walk_direction = -1;
    block.walked = -0x30000;
    block.walk_phase = 0x8000;
    block.walk_cycle = 2;
    match.state.data.frame.frame = 7;
    block.right_held = 1;
    run_frame(match);
    CHECK(block.walk_direction == 1);
    CHECK(block.walk_start_frame == 7u);
    CHECK(block.walk_start_x == 130 * 0x10000);
    CHECK(block.walk_phase == 0u);
    CHECK(block.walk_cycle == -1);
    CHECK(block.walked == 0x8000);
    CHECK(worm.entity.block.x == pixels(130, 0x8000));
    CHECK(state_of(worm) == WormState::WALKING);
}

TEST_CASE("before logic version 48 a walk starts again when the worm faces away from its keys", "[worm frame]") {
    struct Case {
        std::int32_t version;
        std::uint32_t facing_locked;
        std::int32_t walked;
        bool restarts;
    };

    // Walking right with the right key held, but facing left.
    for (const Case& test : {Case{47, 0, 0x30000, true}, Case{48, 0, 0x30000, false}, Case{47, 1, -0x30000, true},
                             Case{47, 1, 0x30000, false}}) {
        CAPTURE(test.version, test.facing_locked, test.walked);
        TestMatch match = on_ground();
        match.state.settings.logic_version = test.version;
        Worm& worm = match.worm(1, 1);
        WormBlock& block = worm.block;
        worm.entity.block.state = std::to_underlying(WormState::WALKING);
        block.walk_speed = 0x10000;
        block.walk_direction = 1;
        block.facing = -1;
        block.facing_locked = test.facing_locked;
        block.walked = test.walked;
        block.walk_cycle = 2;
        match.state.data.frame.frame = 7;
        block.right_held = 1;
        run_frame(match);
        CHECK((block.walk_start_frame == 7u) == test.restarts);
        CHECK((block.walk_cycle == -1) == test.restarts);
    }
}

TEST_CASE("under the scheme's walk pause a worm waits before it walks on the way it went", "[worm frame]") {
    TestMatch match = on_ground();
    match.state.settings.walk_pause = -1;
    Worm& worm = match.worm(1, 1);
    WormBlock& block = worm.block;
    block.facing = -1;
    // A pixel walked right from frame 10: (50 * 1.0 + 26.99) / 27 is a
    // pause of two frames.
    block.walked = 0x10000;
    block.walk_start_frame = 10;
    match.state.data.frame.frame = 11;
    block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == Fixed::from_int(130));
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(block.walk_start_frame == 10u);
    CHECK(block.walked == 0x10000);
    CHECK(block.facing == -1);
    CHECK(block.walk_direction == 1);

    match.state.data.frame.frame = 12;
    block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == pixels(130, 0x8000));
    CHECK(block.walk_start_frame == 12u);
    CHECK(block.walked == 0x8000);
    CHECK(block.facing == 1);
}

TEST_CASE("the walk pause does not hold a worm going back the other way", "[worm frame]") {
    TestMatch match = on_ground();
    match.state.settings.walk_pause = -1;
    Worm& worm = match.worm(1, 1);
    worm.block.walked = -0x10000;
    worm.block.walk_start_frame = 10;
    match.state.data.frame.frame = 11;
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == pixels(130, 0x8000));
}

TEST_CASE("a worm whose facing is locked walks without turning", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    worm.block.facing = -1;
    worm.block.facing_right = 1;
    worm.block.facing_locked = 1;
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == pixels(130, 0x8000));
    CHECK(worm.block.facing == -1);
    CHECK(worm.block.facing_right == 1);
    // The lock is the frame's only.
    CHECK(worm.block.facing_locked == 0u);
}

TEST_CASE("a worm that cannot walk only turns", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    worm.block.cannot_walk = 1;
    worm.block.facing = -1;
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.block.facing == 1);
    CHECK(worm.entity.block.x == Fixed::from_int(130));
    CHECK(state_of(worm) == WormState::IDLE);
}

namespace {

// What a walk into a wall leaves of the worm.
struct WallStop {
    WormState state;
    std::int32_t facing;
};

// A worm in `state` steps right into a wall 21 pixels high that it stands
// against: its first half pixel takes it into the wall.
WallStop walk_into_wall(WormState state, std::int32_t version) {
    TestMatch match = on_ground();
    fill(match, 131, 480, 132, 501);
    match.state.settings.logic_version = version;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.x = pixels(130, 0xC000);
    worm.entity.block.state = std::to_underlying(state);
    worm.block.facing = -1;
    worm.block.walk_speed = 0x10000;
    worm.block.walk_direction = 1;
    worm.block.walk_start_x = worm.entity.block.x.raw();
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == pixels(130, 0xC000));
    return {.state = state_of(worm), .facing = worm.block.facing};
}

WormState state_of(TestMatch& match) { return state_of(match.worm(1, 1)); }

}  // namespace

TEST_CASE("a wall too high to climb stops a walk", "[worm frame]") {
    // A worm standing turns to the wall and stays as it is.
    const WallStop standing = walk_into_wall(WormState::IDLE, 400);
    CHECK(standing.state == WormState::IDLE);
    CHECK(standing.facing == 1);
    CHECK(walk_into_wall(WormState::IDLE_BLOCKED, 400).state == WormState::IDLE_BLOCKED);
    // An aiming one stands.
    CHECK(walk_into_wall(WormState::AIMING, 400).state == WormState::IDLE);

    // A walking one stops; logic version 31 alone leaves it stuck.
    const WallStop walker = walk_into_wall(WormState::WALKING, 400);
    CHECK(walker.state == WormState::IDLE);
    CHECK(walk_into_wall(WormState::WALKING, 31).state == WormState::STUCK);
    CHECK(walk_into_wall(WormState::WALKING, 30).state == WormState::IDLE);
}

TEST_CASE("a worm walking where no ground is in reach is left stuck a pixel on", "[worm frame]") {
    // Neither the half-pixel step nor a whole pixel finds ground within 8
    // pixels below: the worm falls, and the walk then leaves it stuck where
    // the whole pixel took it.
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(state_of(worm) == WormState::STUCK);
    CHECK(worm.entity.block.x == Fixed::from_int(131));
    CHECK(worm.entity.block.y == Fixed::from_int(500));
    CHECK(worm.block.walked == 0x10000);

    // Before logic version 31 it stands idle.
    TestMatch old = one_worm();
    old.state.settings.logic_version = 30;
    old.worm(1, 1).block.right_held = 1;
    run_frame(old);
    CHECK(state_of(old) == WormState::IDLE);

    // Any weapon in hand but the Bungee leaves it stuck too.
    TestMatch armed = one_worm();
    armed.worm(1, 1).block.weapon = 5;
    armed.worm(1, 1).block.right_held = 1;
    run_frame(armed);
    CHECK(state_of(armed) == WormState::STUCK);
}

TEST_CASE("a worm at the edge of a hole steps on to the ground a pixel away", "[worm frame]") {
    TestMatch match = one_worm();
    make_landscape(match, 256, 600);
    // Ground either side of the worm's column.
    fill(match, 0, 501, 130, 600);
    fill(match, 131, 501, 256, 600);
    Worm& worm = match.worm(1, 1);
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(state_of(worm) == WormState::WALKING);
    CHECK(worm.entity.block.x == Fixed::from_int(131));
    CHECK(worm.block.walked == 0x10000);
}

TEST_CASE("a worm aiming, stuck or blocked walks off too, but not one in the air", "[worm frame]") {
    for (const WormState state : {WormState::AIMING, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        TestMatch match = on_ground();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.right_held = 1;
        run_frame(match);
        CHECK(state_of(worm) == WormState::WALKING);
        CHECK(worm.entity.block.x == pixels(130, 0x8000));
    }

    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::JUMPING);
    set_moving(worm);
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == Fixed::from_int(130));
}

TEST_CASE("from logic version 152 a weapon move keeps a worm from walking", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    // A rope flying up, far.
    worm.block.rope_flying = 1;
    worm.block.rope_max_reach = 100;
    worm.block.rope_angle = 0x8000;
    worm.block.right_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == Fixed::from_int(130));

    TestMatch old = on_ground();
    old.state.settings.logic_version = 151;
    Worm& old_worm = old.worm(1, 1);
    old_worm.block.rope_flying = 1;
    old_worm.block.right_held = 1;
    run_frame(old);
    CHECK(old_worm.entity.block.x == pixels(130, 0x8000));
}

TEST_CASE("a team's fast walk speeds its worm up a little each frame, up to twice the pace", "[worm frame]") {
    const auto speed_after = [](std::int32_t speed) {
        TestMatch match = on_ground();
        match.state.data.teams.teams[0].flags = 2;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::WALKING);
        worm.block.walk_speed = speed;
        worm.block.walk_direction = 1;
        worm.block.walk_start_x = worm.entity.block.x.raw();
        worm.block.right_held = 1;
        run_frame(match);
        return worm.block.walk_speed;
    };
    CHECK(speed_after(0x10000) == 0x10000 + 0x7AE);
    CHECK(speed_after(0x1F900) == 0x20000);
    // Below the normal pace it starts from it.
    CHECK(speed_after(0) == 0x10000);
}

TEST_CASE("keys held both ways cancel out", "[worm frame]") {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    worm.block.left_held = 1;
    worm.block.right_held = 1;
    worm.block.up_held = 1;
    worm.block.down_held = 1;
    run_frame(match);
    CHECK(worm.entity.block.x == Fixed::from_int(130));
    CHECK_FALSE(noted(match, "a worm aiming"));
    CHECK(worm.block.left_held == 0u);
    CHECK(worm.block.right_held == 0u);
    CHECK(worm.block.up_held == 0u);
    CHECK(worm.block.down_held == 0u);
}

TEST_CASE("the aim keys' cooldowns count down, and a negative one clears once its key is up", "[worm frame]") {
    TestMatch match = one_worm();
    WormBlock& block = match.worm(1, 1).block;
    block.aim_up_cooldown = 3;
    block.aim_down_cooldown = 1;
    run_frame(match);
    CHECK(block.aim_up_cooldown == 2u);
    CHECK(block.aim_down_cooldown == 0u);

    block.aim_up_cooldown = 0xFFFFFFFF;
    block.aim_down_cooldown = 0xFFFFFFFF;
    block.up_held = 1;
    run_frame(match);
    CHECK(block.aim_up_cooldown == 0xFFFFFFFFu);
    CHECK(block.aim_down_cooldown == 0u);

    block.aim_up_cooldown = 0xFFFFFFFF;
    block.aim_down_cooldown = 0xFFFFFFFF;
    block.down_held = 1;
    run_frame(match);
    CHECK(block.aim_up_cooldown == 0u);
    CHECK(block.aim_down_cooldown == 0xFFFFFFFFu);
}

TEST_CASE("the keys of a worm on the jet pack steer it, not its aim, and are dropped", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::JET_PACK);
    worm.block.aim_up_cooldown = 3;
    worm.block.left_held = 1;
    run_frame(match);
    CHECK(worm.block.facing == -1);
    CHECK(worm.block.aim_up_cooldown == 3u);
    CHECK(worm.block.left_held == 0u);
}

TEST_CASE("the keys of a worm on a parachute push it and are dropped", "[worm frame]") {
    TestMatch match = one_worm();
    match.state.world.water.gravity = 0x2000;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::PARACHUTE);
    worm.block.has_turn = 1;
    worm.block.aim_up_cooldown = 3;
    worm.block.left_held = 1;
    run_frame(match);
    CHECK_FALSE(noted(match, "a worm's keys on the jet pack or bungee"));
    CHECK(worm.block.aim_up_cooldown == 3u);
    CHECK(worm.block.left_held == 0u);
    CHECK(worm.entity.block.speed_x < Fixed{});
}

TEST_CASE("an aim key stops a walk", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::WALKING);
    worm.block.up_held = 1;
    run_frame(match);
    // With nothing in hand there is nothing to aim.
    CHECK(state_of(worm) == WormState::IDLE);
    CHECK(worm.block.aim_angle == 0);
}

namespace {

// The worm's turn is active and it holds weapon kind 5, aimed with the
// keys, its aim level, facing right.
void arm_for_aim(TestMatch& match) {
    match.state.setup.weapons[5].aim_style = AimStyle::AIMED;
    Worm& worm = match.worm(1, 1);
    worm.block.weapon = 5;
    worm.block.active = 1;
    worm.block.facing_right = 1;
    worm.block.aim_angle = 0x8000;
}

}  // namespace

TEST_CASE("a standing worm aims with the keys unless its turn is running", "[worm frame]") {
    for (const WormState state : {WormState::IDLE, WormState::AIMING, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        TestMatch match = one_worm();
        arm_for_aim(match);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.down_held = 1;
        run_frame(match);
        CAPTURE(state);
        // Facing right, the down key raises the aim by one step.
        CHECK(worm.block.aim_angle == 0x8200);
        CHECK(state_of(worm) == WormState::AIMING);
    }

    TestMatch running = one_worm();
    arm_for_aim(running);
    running.record(1, 1).turn_running = 1;
    running.worm(1, 1).block.up_held = 1;
    run_frame(running);
    CHECK(running.worm(1, 1).block.aim_angle == 0x8000);
}

TEST_CASE("a worm in the air aims only the weapon of its running turn", "[worm frame]") {
    const auto aims = [](std::uint32_t running, std::uint32_t weapon) {
        TestMatch match = one_worm();
        arm_for_aim(match);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FALLING);
        set_moving(worm);
        worm.block.weapon = weapon;
        worm.block.up_held = 1;
        match.record(1, 1).turn_running = running;
        run_frame(match);
        return worm.block.aim_angle != 0x8000;
    };
    CHECK(aims(1, 5));
    CHECK_FALSE(aims(1, 0));
    CHECK_FALSE(aims(0, 5));
}

TEST_CASE("in the air only a weapon aimed with the keys or utility 11 turns", "[worm frame]") {
    struct Case {
        AimStyle aim_style;
        std::int32_t type;
        bool turns;
    };

    for (const Case test :
         {Case{AimStyle::IN_PLACE, 11, true}, Case{AimStyle::IN_PLACE, 3, false}, Case{AimStyle::PLACED, 0, false}}) {
        TestMatch match = one_worm();
        arm_for_aim(match);
        match.state.setup.weapons[5].aim_style = test.aim_style;
        match.state.setup.weapons[5].type = test.type;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FALLING);
        set_moving(worm);
        worm.block.up_held = 1;
        match.record(1, 1).turn_running = 1;
        run_frame(match);
        CAPTURE(test.aim_style, test.type);
        CHECK((worm.block.aim_angle != 0x8000) == test.turns);
    }
}

TEST_CASE("a worm firing again counts its shot's delay down like a first shot", "[worm frame]") {
    for (const WormState state : {WormState::FIRING, WormState::FIRING_AGAIN}) {
        TestMatch match = one_worm();
        match.state.setup.weapons[5].aim_style = AimStyle::AIMED;
        Worm& worm = match.worm(1, 1);
        worm.block.weapon = 5;
        worm.entity.block.state = std::to_underlying(state);
        worm.block.fire_delay = 2;
        run_frame(match);
        CAPTURE(state);
        CHECK(worm.block.fire_delay == 1);
        CHECK(state_of(worm) == state);
    }
}

// --- The states ---

TEST_CASE("a standing worm's animation goes back to its idle one", "[worm frame]") {
    for (const WormState state : {WormState::IDLE, WormState::STUCK, WormState::IDLE_BLOCKED}) {
        TestMatch match = one_worm();
        time_sprites(match, {185});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        run_frame(match);
        CHECK(worm.animation.glyph == 185);
    }
}

TEST_CASE("the Blow Torch's and the Axe's states run their frames", "[worm frame]") {
    TestMatch torch = one_worm();
    Worm& burner = torch.worm(1, 1);
    burner.entity.block.state = std::to_underlying(WormState::BLOW_TORCH);
    run_frame(torch);
    // Without the torch's animation it waits.
    CHECK(state_of(burner) == WormState::BLOW_TORCH);
    CHECK(torch.state.unported.parts.empty());

    TestMatch axe = one_worm();
    Worm& swinger = axe.worm(1, 1);
    swinger.entity.block.state = std::to_underlying(WormState::AXE);
    run_frame(axe);
    // Without the swing's animations it stands.
    CHECK(state_of(swinger) == WormState::IDLE);
}

TEST_CASE("the rope's shot ends in aim, or at rest without a weapon, once no weapon move runs", "[worm frame]") {
    TestMatch armed = one_worm();
    armed.worm(1, 1).entity.block.state = std::to_underlying(WormState::SHOOTING_ROPE);
    armed.worm(1, 1).block.weapon = 5;
    run_frame(armed);
    CHECK(state_of(armed) == WormState::AIMING);

    TestMatch unarmed = one_worm();
    unarmed.worm(1, 1).entity.block.state = std::to_underlying(WormState::SHOOTING_ROPE);
    run_frame(unarmed);
    CHECK(state_of(unarmed) == WormState::IDLE);

    TestMatch moving = one_worm();
    moving.worm(1, 1).entity.block.state = std::to_underlying(WormState::SHOOTING_ROPE);
    moving.worm(1, 1).block.rope_flying = 1;
    moving.worm(1, 1).block.rope_max_reach = 100;
    moving.worm(1, 1).block.rope_angle = 0x8000;
    run_frame(moving);
    CHECK(state_of(moving) == WormState::SHOOTING_ROPE);
    // It keeps its weapon out: the physics runs on.
    CHECK(moving.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a flung worm's sprite follows its angle and facing", "[worm frame]") {
    for (const WormState state : {WormState::KNOCKED, WormState::FLYING}) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_x = Fixed::from_int(1);
        worm.entity.block.angle = 0x12345;
        worm.block.facing = -1;
        show(worm, 148);
        run_frame(match);
        // The angle's low 16 bits, signed by the facing.
        CHECK(worm.animation.value == -0x2345);
        CHECK(state_of(worm) == state);
    }

    TestMatch other = one_worm();
    Worm& worm = other.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FLYING);
    worm.entity.block.speed_x = Fixed::from_int(1);
    worm.entity.block.angle = 0x2345;
    show(worm, 149, 77);
    run_frame(other);
    CHECK(worm.animation.value == 77);
}

TEST_CASE("a worm settling after a weapon stands once the physics has stopped", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SETTLING);
    worm.block.weapon = 5;
    match.state.data.frame.physics_countdown = 5;
    run_frame(match);
    CHECK(state_of(worm) == WormState::SETTLING);
    // Settling keeps the weapon out but does not hold the physics.
    CHECK(match.state.data.frame.physics_countdown == 5);

    match.state.data.frame.physics_countdown = 0;
    run_frame(match);
    CHECK(state_of(worm) == WormState::IDLE);
    // Out of a weapon state with every shot fired, the weapon is put away.
    CHECK(worm.block.weapon == 0u);
}

TEST_CASE("state SUICIDE_BOMBER's frame is the Suicide Bomber's, which waits for its animation", "[worm frame]") {
    TestMatch match = one_worm();
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::SUICIDE_BOMBER);
    run_frame(match);
    CHECK(match.state.unported.parts.empty());
    CHECK(state_of(match) == WormState::SUICIDE_BOMBER);
}

TEST_CASE("a worm's parachute closes once its turn is over, and it falls", "[worm frame]") {
    const auto after = [](std::uint32_t has_turn, std::uint32_t turn_ending) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::PARACHUTE);
        set_moving(worm);
        worm.block.has_turn = has_turn;
        worm.block.turn_ending = turn_ending;
        run_frame(match);
        return state_of(worm);
    };
    CHECK(after(0, 0) == WormState::FALLING);
    CHECK(after(1, 1) == WormState::FALLING);
    CHECK(after(1, 0) == WormState::PARACHUTE);
}

TEST_CASE("a tumbling worm faces where it flies and its sprite turns with its course", "[worm frame]") {
    struct Case {
        WormState state;
        std::int32_t speed_x;
        std::int32_t speed_y;
        std::int32_t facing_before;
        std::int32_t facing_after;
        std::int32_t value;
    };

    // The course's angle is doubled, folded back past a whole turn, and
    // scaled by 0xFFFF / 0x10000: left is 0xC000, doubled 0x18000, folded
    // 0x8000; right is 0x4000, doubled 0x8000; down is 0x8000, doubled a
    // whole turn; up is 0.
    for (const Case& test :
         {Case{WormState::TUMBLING, -0x10000, 0, 1, -1, 0x7FFF},
          Case{WormState::TUMBLING_NEW, 0x10000, 0, -1, 1, 0x7FFF},
          Case{WormState::TUMBLING, 0, 0x10000, -1, -1, 0xFFFF}, Case{WormState::TUMBLING_NEW, 0, -0x10000, 1, 1, 0}}) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(test.state);
        worm.entity.block.speed_x = Fixed::from_raw(test.speed_x);
        worm.entity.block.speed_y = Fixed::from_raw(test.speed_y);
        worm.block.facing = test.facing_before;
        show(worm, 149, 77);
        run_frame(match);
        CHECK(worm.block.facing == test.facing_after);
        CHECK(worm.animation.value == test.value);
        CHECK(state_of(worm) == test.state);
    }
}

TEST_CASE("a tumbling worm's sprite stays when it is still or shows another sprite", "[worm frame]") {
    TestMatch still = one_worm();
    Worm& resting = still.worm(1, 1);
    resting.entity.block.state = std::to_underlying(WormState::TUMBLING);
    show(resting, 149, 77);
    run_frame(still);
    CHECK(resting.animation.value == 77);

    TestMatch other = one_worm();
    Worm& worm = other.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::TUMBLING);
    worm.entity.block.speed_y = Fixed::from_int(1);
    show(worm, 150, 77);
    run_frame(other);
    CHECK(worm.animation.value == 77);
}

TEST_CASE("a swimming worm moves to the swimmers' layer for its motion", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    const ObjectId id = match.worm_id(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    set_moving(worm);
    run_frame(match);
    CHECK(worm.entity.block.layer == Layer::SWIMMING_WORMS);
    CHECK(match.state.world.layers[7].index_of(id).has_value());
    CHECK_FALSE(match.state.world.layers[2].index_of(id).has_value());
    // On the move it keeps the physics running.
    CHECK(match.state.data.frame.physics_countdown == 12);
    run_frame(match);
    CHECK(worm.entity.block.layer == Layer::SWIMMING_WORMS);

    worm.entity.block.speed_y = Fixed();
    match.state.data.frame.physics_countdown = 0;
    run_frame(match);
    CHECK(worm.entity.block.layer == Layer::FLOATING_WORMS);
    CHECK(match.state.world.layers[6].index_of(id).has_value());
    CHECK(match.state.data.frame.physics_countdown == 0);
    run_frame(match);
    CHECK(worm.entity.block.layer == Layer::FLOATING_WORMS);
}

namespace {

// The match generator's seed for which the second draw of frame 0 picks
// `variant` of a swimming worm's three other ways of treading water.
std::uint32_t seed_for(std::uint32_t variant) {
    for (std::uint32_t seed = 0;; ++seed) {
        wh::math::MatchRandom random(seed);
        random.next(0);

        if ((random.next(0) >> 16) % 3 == variant) {
            return seed;
        }
    }
}

}  // namespace

TEST_CASE("a swimming worm treads water, now and then in another way", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    show(worm, 481);
    worm.block.idle_animation_cooldown = 2;
    run_frame(match);
    CHECK(worm.block.idle_animation_cooldown == 1);
    CHECK(worm.animation.glyph == 481);
    // Not treading water, it waits.
    show(worm, 472);
    run_frame(match);
    CHECK(worm.block.idle_animation_cooldown == 1);

    // When the wait is over the first draw sets the next one, 200 to 299
    // frames; the second picks 478, 480 or 479, which plays before 481.
    const std::array<std::int32_t, 3> ways{478, 480, 479};

    for (std::uint32_t variant = 0; variant < 3; ++variant) {
        TestMatch fresh = one_worm();
        time_sprites(fresh, {478, 479, 480, 481});
        const std::uint32_t seed = seed_for(variant);
        fresh.state.data.random.match_random = seed;
        Worm& swimmer = fresh.worm(1, 1);
        swimmer.entity.block.state = std::to_underlying(WormState::SWIMMING);
        show(swimmer, 481);
        run_frame(fresh);
        wh::math::MatchRandom random(seed);
        const std::uint32_t first = random.next(0);
        random.next(0);
        CHECK(swimmer.block.idle_animation_cooldown == static_cast<std::uint16_t>(first) % 100 + 200);
        CHECK(swimmer.animation.glyph == ways[variant]);
        CHECK(swimmer.animation.queue[1].glyph == 481);
        CHECK(fresh.state.data.random.match_random == random.state());
    }
}

// --- Leaving the match ---

TEST_CASE("a worm below the map's bottom loses its health, says its last words and leaves", "[worm frame]") {
    TestMatch match = one_worm();
    // A team is shown, so message WORM_DIED marks it.
    match.manager().turn.last_team = 1;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.y = Fixed::from_int(1000);
    const std::int32_t colour = worm.block.speech_bank;
    worm.block.handle_slot = 5;
    match.state.data.handles.handle_to_slot[5] = 42;
    const Fixed x = worm.entity.block.x;
    run_frame(match);
    const WormRecord& record = match.record(1, 1);
    // Its figure rises from the map's bottom below it, in its colour, sorted
    // by the handle it held.
    CHECK(match.events.told<DamageFigureRises>() ==
          std::vector{DamageFigureRises{.x = x,
                                        .y = Fixed::from_int(match.state.data.frame.lowest_spawn_y),
                                        .text = {'1', '0', '0'},
                                        .colour = colour,
                                        .handle = 42}});
    CHECK(record.health == 0);
    CHECK(record.pending_damage == 100u);
    CHECK(worm.block.damage_taken == 100);
    CHECK(text(std::span(worm.block.health_text).subspan(9)) == "100");
    CHECK(match.state.transient.lines.head == 1u);
    CHECK(match.manager().turn.worm_died == 1u);
    CHECK(record.control_state == WormState::DEAD);
    CHECK(removed(match, match.worm_id(1, 1)));
}

TEST_CASE("a worm with no health left below the map's bottom has none to lose", "[worm frame]") {
    TestMatch match = one_worm();
    match.record(1, 1).health = 0;
    match.worm(1, 1).entity.block.y = Fixed::from_int(1000);
    run_frame(match);
    CHECK(match.record(1, 1).pending_damage == 0u);
    CHECK(match.worm(1, 1).block.damage_taken == 0);
    CHECK(match.events.told<DamageFigureRises>().empty());
    CHECK(match.record(1, 1).control_state == WormState::DEAD);
}

TEST_CASE("before logic version 224 a worm below the map leaves with its health", "[worm frame]") {
    TestMatch match = one_worm();
    match.state.settings.logic_version = 223;
    match.worm(1, 1).entity.block.y = Fixed::from_int(1000);
    run_frame(match);
    CHECK(match.record(1, 1).health == 100);
    CHECK(text(std::span(match.worm(1, 1).block.health_text).subspan(9)).empty());
    // With no damage figure, none rises.
    CHECK(match.events.told<DamageFigureRises>().empty());
    CHECK(removed(match, match.worm_id(1, 1)));
}

TEST_CASE("before logic version 224 a drowned worm's figure rises from where the worm is", "[worm frame]") {
    TestMatch match = one_worm();
    match.state.settings.logic_version = 223;
    Worm& worm = match.worm(1, 1);
    const Fixed y = Fixed::from_raw(0x3E80001);
    worm.entity.block.y = y;
    worm.block.damage_taken = 7;
    run_frame(match);
    const std::vector<DamageFigureRises> figures = match.events.told<DamageFigureRises>();
    REQUIRE(figures.size() == 1);
    CHECK(figures[0].y == y);
}

TEST_CASE("a drowned worm with no handle sorts its figure by the registry's capacity above 0x100, else its next",
          "[worm frame]") {
    struct Case {
        std::uint32_t capacity;
        std::int32_t handle;
    };

    for (const Case test : {Case{0x400, 0x400}, Case{0x100, 7}}) {
        CAPTURE(test.capacity);
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.block.handle_slot = -1;
        match.state.data.handles.capacity = test.capacity;
        match.state.data.handles.next_handle = 7;
        worm.entity.block.y = Fixed::from_int(1000);
        run_frame(match);
        const std::vector<DamageFigureRises> figures = match.events.told<DamageFigureRises>();
        REQUIRE(figures.size() == 1);
        CHECK(figures[0].handle == test.handle);
    }
}

TEST_CASE("a drowned worm's handle slot past the registry is noted, not read", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.block.handle_slot = static_cast<std::int32_t>(HANDLE_SLOTS);
    worm.entity.block.y = Fixed::from_int(1000);
    run_frame(match);
    const std::vector<DamageFigureRises> figures = match.events.told<DamageFigureRises>();
    REQUIRE(figures.size() == 1);
    CHECK(figures[0].handle == 0);
    CHECK(std::ranges::find(match.state.unported.parts, std::string_view{"an entity-handle index out of range"}) !=
          match.state.unported.parts.end());
}

TEST_CASE("a passive team's worm leaves without a word", "[worm frame]") {
    TestMatch match = one_worm();
    match.state.settings.roster[0].passive = 1;
    match.worm(1, 1).entity.block.y = Fixed::from_int(1000);
    run_frame(match);
    CHECK(match.state.transient.lines.head == 0u);
    CHECK(removed(match, match.worm_id(1, 1)));
}

namespace {

// The state after a frame of an out-of-health worm without its turn.
WormState dead_worm_state(std::int32_t version, WormState state, std::uint8_t rules, std::int32_t flung, bool moving) {
    TestMatch match = one_worm();
    match.state.settings.logic_version = version;
    match.state.setup.control_rules = rules;
    match.record(1, 1).health = 0;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.entity.block.projectile_physics = flung;

    if (moving) {
        set_moving(worm);
    }

    run_frame(match);
    return state_of(worm);
}

}  // namespace

TEST_CASE("in logic versions 484 to 486 a flung worm out of health is knocked", "[worm frame]") {
    CHECK(dead_worm_state(485, WormState::IDLE, 0, 1, true) == WormState::KNOCKED);
    CHECK(dead_worm_state(485, WormState::IDLE, 0, 0, false) == WormState::IDLE);
    CHECK(dead_worm_state(483, WormState::IDLE, 0, 1, false) == WormState::IDLE);
}

TEST_CASE("from logic version 487 a worm out of health lets go of what it held", "[worm frame]") {
    CHECK(dead_worm_state(487, WormState::JET_PACK, 1, 0, true) == WormState::FALLING);
    CHECK(dead_worm_state(487, WormState::NINJA_ROPE, 1, 0, false) == WormState::IDLE);
    CHECK(dead_worm_state(487, WormState::BUNGEE, 1, 0, false) == WormState::IDLE);
    CHECK(dead_worm_state(487, WormState::PARACHUTE, 1, 0, true) == WormState::FALLING);
    // Under the plain control rules, or holding nothing, it goes on.
    CHECK(dead_worm_state(487, WormState::JET_PACK, 0, 0, false) == WormState::JET_PACK);
    CHECK(dead_worm_state(487, WormState::FALLING, 1, 0, true) == WormState::FALLING);
}

TEST_CASE("a worm at rest after a lethal landing falls over, or lies dead", "[worm frame]") {
    for (const WormState state : {WormState::IDLE, WormState::SWIMMING, WormState::IDLE_BLOCKED}) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.block.landing_kind = LandingKind::FALLEN;
        run_frame(match);
        CHECK(state_of(worm) == WormState::FALLEN);
        CHECK(worm.block.lost_control == 1u);
        CHECK(match.state.data.frame.physics_countdown == 12);
    }

    TestMatch lying = one_worm();
    lying.worm(1, 1).block.landing_kind = LandingKind::DEAD;
    run_frame(lying);
    CHECK(state_of(lying) == WormState::LANDED_DEAD);
    CHECK(lying.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a worm still moving, or in another state, waits to fall over", "[worm frame]") {
    TestMatch moving = one_worm();
    moving.worm(1, 1).block.landing_kind = LandingKind::FALLEN;
    set_moving(moving.worm(1, 1));
    run_frame(moving);
    CHECK(state_of(moving) == WormState::FALLING);

    TestMatch wedged = one_worm();
    wedged.worm(1, 1).block.landing_kind = LandingKind::FALLEN;
    wedged.worm(1, 1).entity.block.state = std::to_underlying(WormState::STUCK);
    run_frame(wedged);
    CHECK(state_of(wedged) == WormState::STUCK);
}

TEST_CASE("a fallen worm says its last words as it goes down and dies once down", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    const ObjectId id = match.worm_id(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FALLEN);
    // Until its sprite falls over, it waits with the physics running.
    run_frame(match);
    CHECK(match.state.data.frame.physics_countdown == 12);
    CHECK(worm.block.last_words_said == 0);
    CHECK(match.state.data.random.match_random == 0u);

    show(worm, 506, 17246);
    run_frame(match);
    CHECK(worm.block.last_words_said == 1);
    CHECK(match.state.data.random.match_random == wh::math::MatchRandom(0).next(0));
    // Said once.
    const std::uint32_t drawn = match.state.data.random.match_random;
    run_frame(match);
    CHECK(match.state.data.random.match_random == drawn);
    CHECK_FALSE(removed(match, id));

    show(worm, 506, 0x10000);
    run_frame(match);
    CHECK(removed(match, id));
    CHECK(match.record(1, 1).control_state == WormState::DEAD);
    CHECK(gravestones(match) == 1u);
    CHECK(match.state.transient.lines.head == 1u);
}

TEST_CASE("a fallen worm's last words wait for its fall, and are bye-bye or oh dear by the match's random number",
          "[worm frame]") {
    // From the match's random number 0 the draw has bit 16 clear, from 2 set.
    for (const auto& [seed, line] :
         {std::pair{0U, wh::ids::SpeechCategory::OH_DEAR}, std::pair{2U, wh::ids::SpeechCategory::BYE_BYE}}) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FALLEN);
        match.state.data.random.match_random = seed;
        show(worm, 506, 10000);
        run_frame(match);
        CHECK(worm.block.last_words_said == 0);
        show(worm, 506, 17246);
        run_frame(match);
        const auto queued = match.events.told<SoundQueued>();
        REQUIRE_FALSE(queued.empty());
        CHECK(queued.back().sound == wh::ids::Sound{wh::ids::SpeechLine{.team = 1, .line = line}});
    }
}

TEST_CASE("a worm going off the side dies once its sprite is shown", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    const ObjectId id = match.worm_id(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::OFF_SIDE);
    run_frame(match);
    CHECK_FALSE(removed(match, id));
    CHECK(match.state.data.frame.physics_countdown == 12);

    show(worm, 640);
    run_frame(match);
    CHECK(removed(match, id));
    CHECK(gravestones(match) == 1u);
}

TEST_CASE("a worm off the side still carried by a push first sinks a little further", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::OFF_SIDE);
    worm.entity.block.halve_impulse = 1;
    show(worm, 640);
    run_frame(match);
    // 0.8 pixels below where the frame found it.
    CHECK(worm.entity.block.y == pixels(500, 52428));
    CHECK_FALSE(removed(match, match.worm_id(1, 1)));

    // With the ground in the way it dies.
    TestMatch blocked = on_ground();
    Worm& sinking = blocked.worm(1, 1);
    sinking.entity.block.state = std::to_underlying(WormState::OFF_SIDE);
    sinking.entity.block.halve_impulse = 1;
    sinking.entity.block.y = pixels(500, 0x8000);
    show(sinking, 640);
    run_frame(blocked);
    CHECK(removed(blocked, blocked.worm_id(1, 1)));
}

// --- Falling fast ---

TEST_CASE("a worm falling 8 pixels a frame or more is knocked flying", "[worm frame]") {
    for (const WormState state : {WormState::FIRE_PUNCH, WormState::JUMPING, WormState::FALLING, WormState::SLIDING}) {
        TestMatch match = one_worm();
        match.state.settings.fall_damage = 7;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        worm.entity.block.speed_y = Fixed::from_int(8);
        run_frame(match);
        CHECK(state_of(worm) == WormState::FLYING);
        CHECK(worm.block.fall_damage == 7u);
    }

    // Slower, it goes on as it was, with the scheme's fall damage.
    TestMatch slow = one_worm();
    slow.state.settings.fall_damage = 7;
    Worm& worm = slow.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::FIRE_PUNCH);
    worm.entity.block.speed_y = Fixed::from_int(1);
    run_frame(slow);
    CHECK(state_of(worm) == WormState::FIRE_PUNCH);
    CHECK(worm.block.fall_damage == 7u);
}

TEST_CASE("a worm falling fast opens the parachute in its hand during its turn, or is knocked flying", "[worm frame]") {
    const auto opens = [](std::uint32_t weapon, std::uint32_t has_turn, std::uint32_t turn_ending) {
        TestMatch match = one_worm();
        WeaponDef& parachute = match.state.setup.weapons[5];
        parachute.aim_style = AimStyle::IN_PLACE;
        parachute.type = std::to_underlying(InPlaceType::PARACHUTE);
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FALLING);
        worm.entity.block.speed_y = Fixed::from_int(8);
        worm.block.weapon = weapon;
        worm.block.has_turn = has_turn;
        worm.block.turn_ending = turn_ending;
        run_frame(match);

        if (state_of(worm) == WormState::PARACHUTE) {
            return true;
        }

        CHECK(state_of(worm) == WormState::FLYING);
        return false;
    };
    CHECK(opens(5, 1, 0));
    CHECK_FALSE(opens(0, 1, 0));
    CHECK_FALSE(opens(5, 0, 0));
    CHECK_FALSE(opens(5, 1, 1));
}

// --- Coming to rest ---

TEST_CASE("states of their own outlast the worm coming to rest", "[worm frame]") {
    for (const WormState state :
         {WormState::KAMIKAZE, WormState::PNEUMATIC_DRILL, WormState::TELEPORTING, WormState::SETTLING,
          WormState::SUICIDE_BOMBER, WormState::JET_PACK, WormState::BUNGEE, WormState::SWIMMING}) {
        TestMatch match = one_worm();
        // The bungee's turn still runs.
        match.worm(1, 1).block.has_turn = 1;
        // Settling waits for the physics.
        match.state.data.frame.physics_countdown = 5;
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        // The drill drills on.
        match.worm(1, 1).block.tool_ms = 1000;
        run_frame(match);
        CHECK(state_of(match) == state);
    }
}

TEST_CASE("a worm in the air that has come to rest stands", "[worm frame]") {
    for (const WormState state :
         {WormState::KNOCKED, WormState::JUMPING, WormState::PARACHUTE, WormState::FALLING, WormState::FLYING,
          WormState::TUMBLING, WormState::DROWNING, WormState::TUMBLING_NEW}) {
        TestMatch match = one_worm();
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(state);
        // Its turn keeps the parachute open until the worm is at rest.
        worm.block.has_turn = 1;
        worm.block.rope_used = 7;
        run_frame(match);
        CHECK(state_of(worm) == WormState::IDLE);
        CHECK(worm.block.rope_used == 0);
    }
}

TEST_CASE("a worm in the air keeps its state while it moves", "[worm frame]") {
    for (const WormState state :
         {WormState::KNOCKED, WormState::JUMPING, WormState::FALLING, WormState::SLIDING, WormState::FLYING,
          WormState::TUMBLING, WormState::DROWNING, WormState::TUMBLING_NEW}) {
        TestMatch match = one_worm();
        match.worm(1, 1).entity.block.state = std::to_underlying(state);
        set_moving(match.worm(1, 1));
        run_frame(match);
        CHECK(state_of(match) == state);
    }
}

TEST_CASE("logic versions 44 to 493, or no weapon move, forget the weapon's mark at rest", "[worm frame]") {
    const auto mark_after = [](std::int32_t version, std::int32_t weapon_move) {
        TestMatch match = one_worm();
        match.state.settings.logic_version = version;
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::FALLING);
        worm.block.rope_used = 7;
        worm.block.rope_flying = weapon_move;
        worm.block.rope_max_reach = 100;
        worm.block.rope_angle = 0x8000;
        run_frame(match);
        CHECK(state_of(worm) == WormState::IDLE);
        return worm.block.rope_used;
    };
    CHECK(mark_after(43, 0) == 7);
    CHECK(mark_after(44, 0) == 0);
    CHECK(mark_after(493, 1) == 0);
    CHECK(mark_after(494, 0) == 0);
    CHECK(mark_after(494, 1) == 7);
}

TEST_CASE("the slope the worm faces turns its stance past a third of a pixel per pixel", "[worm frame]") {
    struct Case {
        SlopeStance before;
        std::int32_t slope;
        std::int32_t facing;
        SlopeStance after;
    };

    constexpr auto UP = SlopeStance::UPHILL;
    constexpr auto LEVEL = SlopeStance::LEVEL;
    constexpr auto DOWN = SlopeStance::DOWNHILL;
    constexpr auto UNKNOWN = static_cast<SlopeStance>(5);
    for (const Case& test : {Case{UP, 0, 1, LEVEL}, Case{UP, -1, 1, UP}, Case{LEVEL, 21627, 1, DOWN},
                             Case{LEVEL, -21627, 1, UP}, Case{LEVEL, 21626, 1, LEVEL}, Case{LEVEL, 21627, -1, UP},
                             Case{DOWN, 0, 1, LEVEL}, Case{DOWN, 1, 1, DOWN}, Case{UNKNOWN, 99999, 1, UNKNOWN}}) {
        TestMatch match = one_worm();
        WormBlock& block = match.worm(1, 1).block;
        block.slope_direction = test.before;
        block.ground_slope = test.slope;
        block.facing = test.facing;
        run_frame(match);
        CHECK(block.slope_direction == test.after);
    }
}

namespace {

// The state of a worm after a frame at pixel `x`, during its turn;
// `expected_off_map` is checked against what the frame records.
WormState state_at(WormState state, std::int32_t x, bool moving, std::int32_t expected_off_map) {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.entity.block.x = Fixed::from_int(x);

    if (moving) {
        set_moving(worm);
    }

    worm.block.has_turn = 1;
    worm.block.off_map = 1 - expected_off_map;
    run_frame(match);
    CHECK(worm.block.off_map == expected_off_map);
    return state_of(worm);
}

}  // namespace

TEST_CASE("past the map's sides a worm lets go of the jet pack, rope or parachute", "[worm frame]") {
    for (const WormState state :
         {WormState::JET_PACK, WormState::NINJA_ROPE, WormState::BUNGEE, WormState::PARACHUTE}) {
        CHECK(state_at(state, -9, true, 1) == WormState::IDLE);
    }

    CHECK(state_at(WormState::JET_PACK, 1009, true, 1) == WormState::IDLE);
    // Eight pixels out is still on the map.
    CHECK(state_at(WormState::JET_PACK, -8, true, 0) == WormState::JET_PACK);
    // In other states it only notes it is off the map.
    CHECK(state_at(WormState::FALLING, -9, true, 1) == WormState::FALLING);
    CHECK(state_at(WormState::LANDING, -9, false, 1) == WormState::LANDING);
    CHECK(state_at(WormState::IDLE, -9, false, 1) == WormState::IDLE);
}

// --- Whether the physics keeps running ---

namespace {

// The physics countdown after a frame of a worm in `state` under the scheme's
// control rules `rules`.
std::int32_t countdown_after(WormState state, std::uint8_t rules, std::uint32_t has_turn, bool moving,
                             std::int32_t countdown = 0) {
    TestMatch match = one_worm();
    match.state.setup.control_rules = rules;
    match.state.data.frame.physics_countdown = countdown;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.block.has_turn = has_turn;

    if (moving) {
        set_moving(worm);
    }

    run_frame(match);
    return match.state.data.frame.physics_countdown;
}

}  // namespace

TEST_CASE("a swinging worm keeps the physics running under the plain rules, or with its turn from rules 7",
          "[worm frame]") {
    for (const WormState state : {WormState::NINJA_ROPE, WormState::BUNGEE}) {
        CHECK(countdown_after(state, 0, 0, true) == 12);
        CHECK(countdown_after(state, 0, 0, false) == 0);
        CHECK(countdown_after(state, 7, 1, true) == 12);
        CHECK(countdown_after(state, 7, 0, true) == 0);
        CHECK(countdown_after(state, 6, 1, true) == 0);
    }
}

TEST_CASE("a jet pack at rest holds the physics 12 frames under rules 1 to 5", "[worm frame]") {
    TestMatch match = one_worm();
    match.state.setup.control_rules = 1;
    match.worm(1, 1).entity.block.state = std::to_underlying(WormState::JET_PACK);
    run_frame(match);
    CHECK(match.state.data.frame.physics_countdown == 12);
    // The loss of control is not held.
    CHECK(match.state.transient.lose_control_timer == 0);

    // Under no rules, or moving, both as any other state.
    CHECK(countdown_after(WormState::JET_PACK, 0, 0, false) == 12);
    CHECK(countdown_after(WormState::JET_PACK, 1, 0, true) == 12);
    CHECK(countdown_after(WormState::JET_PACK, 6, 0, false) == 0);
    // In its turn below rules 6, as any other state.
    CHECK(countdown_after(WormState::JET_PACK, 1, 1, false) == 12);
    CHECK(countdown_after(WormState::JET_PACK, 6, 1, false) == 0);
    // A countdown held below -12 stays.
    CHECK(countdown_after(WormState::JET_PACK, 1, 0, false, -13) == -13);
}

namespace {

// Whether a frame of a worm in state records it for the camera.
bool looked_at_after(WormState state, std::uint8_t rules, std::uint32_t has_turn, bool moving) {
    TestMatch match = one_worm();
    match.state.setup.control_rules = rules;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    worm.block.has_turn = has_turn;

    if (moving) {
        set_moving(worm);
    }

    run_frame(match);
    const auto& boxes = match.state.transient.camera_focus.by_reason;
    return std::ranges::any_of(boxes, [](const FocusBox& box) { return box.used != 0; });
}

}  // namespace

TEST_CASE("the look message PRESENTATION asked for is taken at the worm's next frame", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::IDLE);
    worm.look_requested = 1;
    run_frame(match);
    CHECK(worm.look_requested == 0);
    const auto& boxes = match.state.transient.camera_focus.by_reason;
    CHECK(std::ranges::any_of(boxes, [](const FocusBox& box) { return box.used != 0; }));
}

TEST_CASE("a worm busy in its state is looked at, unless it holds its weapon out", "[worm frame]") {
    CHECK(looked_at_after(WormState::KNOCKED, 0, 0, true));
    CHECK_FALSE(looked_at_after(WormState::RECOIL, 0, 0, false));
    CHECK_FALSE(looked_at_after(WormState::IDLE, 0, 0, false));
    // A rope, a bungee or a swim while the physics runs for it.
    CHECK(looked_at_after(WormState::SWIMMING, 0, 0, true));
    CHECK_FALSE(looked_at_after(WormState::NINJA_ROPE, 6, 1, true));
    // The jet pack at rest: in its turn or out of it below rules 6, not from 6.
    CHECK(looked_at_after(WormState::JET_PACK, 1, 1, false));
    CHECK(looked_at_after(WormState::JET_PACK, 1, 0, false));
    CHECK_FALSE(looked_at_after(WormState::JET_PACK, 6, 0, false));
}

TEST_CASE("a worm standing, aiming, settling or waiting to be placed holds no physics", "[worm frame]") {
    for (const WormState state : {WormState::AWAITING_SPAWN, WormState::IDLE, WormState::AIMING, WormState::SETTLING,
                                  WormState::STUCK, WormState::IDLE_BLOCKED}) {
        // Settling waits for the physics.
        CHECK(countdown_after(state, 0, 0, false, 5) == 5);
    }

    // Landing, it does; with its weapon out too.
    CHECK(countdown_after(WormState::LANDING, 0, 0, false) == 12);
    CHECK(countdown_after(WormState::CHARGING, 0, 0, false) == 12);
}

TEST_CASE("a worm swimming during its turn ends it", "[worm frame]") {
    TestMatch match = one_worm();
    match.manager().turn.team = 1;
    match.manager().turn.worm = 1;
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(WormState::SWIMMING);
    worm.block.has_turn = 1;
    run_frame(match);
    // Message END_TURN: the manager ends the turn.
    CHECK(match.manager().turn.turn_end_phase == 1u);
    CHECK(match.manager().turn.team == 0u);

    TestMatch without = one_worm();
    without.manager().turn.team = 1;
    without.worm(1, 1).entity.block.state = std::to_underlying(WormState::SWIMMING);
    run_frame(without);
    CHECK(without.manager().turn.team == 1u);
}

// --- Jumps and landings ---

namespace {

// A worm on the ground in `state`, its body at `value` of sprite `glyph`.
TestMatch worm_in(WormState state, std::int32_t glyph = 1, std::int32_t value = 0) {
    TestMatch match = on_ground();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.state = std::to_underlying(state);
    show(worm, glyph, value);
    return match;
}

}  // namespace

TEST_CASE("a jump's wind-up leaps once its animation passes 1.0", "[worm frame]") {
    TestMatch winding = worm_in(WormState::JUMP_WIND_UP, 1, 0xFFFF);
    run_frame(winding);
    CHECK(state_of(winding.worm(1, 1)) == WormState::JUMP_WIND_UP);

    struct Case {
        std::int32_t direction;
        std::int32_t backflip;
        std::int32_t facing;
        std::int32_t sign_x;  // the leap's way along x, by the worm's facing
    };

    // Forward along its facing, the backflip and the back jump against it,
    // and the backspace jump straight up.
    for (const Case& leap : {Case{.direction = 1, .backflip = 0, .facing = 1, .sign_x = 1},
                             Case{.direction = 1, .backflip = 0, .facing = -1, .sign_x = -1},
                             Case{.direction = 0, .backflip = 1, .facing = 1, .sign_x = -1},
                             Case{.direction = -1, .backflip = 0, .facing = 1, .sign_x = -1},
                             Case{.direction = 0, .backflip = 0, .facing = 1, .sign_x = 0}}) {
        CAPTURE(leap.direction, leap.backflip, leap.facing);
        TestMatch match = worm_in(WormState::JUMP_WIND_UP, 1, Fixed::ONE_RAW);
        Worm& worm = match.worm(1, 1);
        worm.block.jump_direction = leap.direction;
        worm.block.backflip = leap.backflip;
        worm.block.facing = leap.facing;
        run_frame(match);
        CHECK(state_of(worm) == WormState::JUMPING);
        CHECK(worm.entity.block.speed_y.raw() < 0);
        const std::int32_t speed_x = worm.entity.block.speed_x.raw();
        CHECK((speed_x > 0 ? 1 : speed_x < 0 ? -1 : 0) == leap.sign_x);
    }
}

TEST_CASE("a hard landing pops once its animation is well on, and the worm stands at 1.0", "[worm frame]") {
    TestMatch early = worm_in(WormState::LANDING_HARD, 1, 44135);
    early.worm(1, 1).block.hard_landing = 1;
    run_frame(early);
    CHECK(early.worm(1, 1).block.hard_landing == 1);
    CHECK(state_of(early.worm(1, 1)) == WormState::LANDING_HARD);

    TestMatch popped = worm_in(WormState::LANDING_HARD, 1, 44136);
    popped.worm(1, 1).block.hard_landing = 1;
    run_frame(popped);
    CHECK(popped.worm(1, 1).block.hard_landing == 0);
    CHECK(std::ranges::any_of(popped.events.told<SoundStarted>(), [](const SoundStarted& sound) {
        return sound.sound == wh::ids::Sound{wh::ids::EffectSample::WORM_POP};
    }));
    CHECK(state_of(popped.worm(1, 1)) == WormState::LANDING_HARD);

    TestMatch done = worm_in(WormState::LANDING_HARD, 1, Fixed::ONE_RAW);
    run_frame(done);
    CHECK(state_of(done.worm(1, 1)) == WormState::IDLE);
    CHECK(done.events.told<SoundStarted>().empty());
}

TEST_CASE("a landing ends at 1.0, and a slide that stops lands hard", "[worm frame]") {
    TestMatch landing = worm_in(WormState::LANDING, 1, Fixed::ONE_RAW - 1);
    run_frame(landing);
    CHECK(state_of(landing.worm(1, 1)) == WormState::LANDING);
    TestMatch landed = worm_in(WormState::LANDING, 1, Fixed::ONE_RAW);
    run_frame(landed);
    CHECK(state_of(landed.worm(1, 1)) == WormState::IDLE);

    TestMatch sliding = worm_in(WormState::SLIDING);
    sliding.worm(1, 1).entity.block.speed_x = Fixed::from_int(1);
    run_frame(sliding);
    CHECK(state_of(sliding.worm(1, 1)) == WormState::SLIDING);
    TestMatch stopped = worm_in(WormState::SLIDING);
    run_frame(stopped);
    CHECK(state_of(stopped.worm(1, 1)) == WormState::LANDING_HARD);
}

TEST_CASE("a worm past the top of its jump turns to its fall", "[worm frame]") {
    TestMatch rising = worm_in(WormState::JUMPING, 508);
    time_sprites(rising, {278, 509});
    Worm& up = rising.worm(1, 1);
    up.entity.block.speed_y = Fixed::from_int(-1);
    const AnimationBlock before = up.animation;
    run_frame(rising);
    CHECK(up.animation.tail == before.tail);

    TestMatch falling = worm_in(WormState::JUMPING, 508);
    time_sprites(falling, {278, 509});
    Worm& down = falling.worm(1, 1);
    // Up in the air, so the ground does not stop it this frame.
    down.entity.block.y = Fixed::from_int(100);
    down.entity.block.speed_y = Fixed::from_raw(0x8000);
    const AnimationBlock queued_before = down.animation;
    run_frame(falling);
    // Two sprites queued: the turn of the jump, then the fall.
    CHECK(down.animation.tail == queued_before.tail + 2);
    CHECK(down.animation.queue[static_cast<std::size_t>(queued_before.tail)].glyph == 278);
    CHECK(down.animation.queue[static_cast<std::size_t>(queued_before.tail) + 1].glyph == 509);
}

TEST_CASE("a burst's pause counts down, then fires its next shot", "[worm frame]") {
    TestMatch match = worm_in(WormState::BURST_PAUSE);
    Worm& worm = match.worm(1, 1);
    worm.block.burst_length = 3;
    worm.block.burst_shots = 1;
    worm.block.burst_delay_ms = 1;
    run_frame(match);
    CHECK(worm.block.burst_shots == 2);
    CHECK(state_of(worm) == WormState::FIRING);
}

TEST_CASE("a walking worm with no key held stands", "[worm frame]") {
    TestMatch match = worm_in(WormState::WALKING);
    run_frame(match);
    CHECK(state_of(match.worm(1, 1)) == WormState::IDLE);
}

TEST_CASE("a walk's footstep sounds as its phase passes half a cycle", "[worm frame]") {
    for (const std::uint32_t phase : {0x7000U, 0x7400U, 0x8000U}) {
        CAPTURE(phase);
        TestMatch match = on_ground();
        time_sprites(match, {137});
        Worm& worm = match.worm(1, 1);
        worm.entity.block.state = std::to_underlying(WormState::WALKING);
        show(worm, 137, static_cast<std::int32_t>(phase));
        worm.block.walk_phase = phase;
        worm.block.walk_speed = Fixed::ONE_RAW;
        worm.block.walk_direction = 1;
        worm.block.facing = 1;
        worm.block.right_held = 1;
        run_frame(match);
        const bool stepped = std::ranges::any_of(match.events.told<SoundStarted>(), [](const SoundStarted& sound) {
            return sound.sound == wh::ids::Sound{wh::ids::EffectSample::WALK_COMPRESS};
        });
        // 3932 on from 0x7400 or from 0x8000 itself passes half a cycle;
        // from 0x7000 it does not reach it.
        CHECK(stepped == (phase != 0x7000U));
    }
}

TEST_CASE("a worm's impact voice waits out its cooldown", "[worm frame]") {
    TestMatch match = one_worm();
    match.worm(1, 1).block.voice_cooldown = 3;
    run_frame(match);
    CHECK(match.worm(1, 1).block.voice_cooldown == 2);
}

TEST_CASE("a worm the water has taken drowns", "[worm frame]") {
    TestMatch match = one_worm();
    Worm& worm = match.worm(1, 1);
    worm.entity.block.drowned = 1;
    run_frame(match);
    CHECK(state_of(worm) == WormState::DROWNING);
    // Drowning, it stays so.
    run_frame(match);
    CHECK(state_of(worm) == WormState::DROWNING);
}
