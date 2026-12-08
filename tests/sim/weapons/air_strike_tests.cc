// SPDX-License-Identifier: GPL-3.0-or-later
// Strikes (weapons/air_strike.cc): the call-in, the frame and the drops.
#include <weapons/air_strike.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::put_word;
using wh::sim::testing::px;

namespace {

// A strike of `drops` drops `spacing` pixels apart, moving drops at
// `drop_speed` 25ths of its speed, of drop kind `drop`.
WeaponDef strike_weapon(AirStrikeDrop drop, std::int32_t drops, std::int32_t spacing, bool one_by_one,
                        std::int32_t drop_speed = 25) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::TARGETED;
    weapon.options = one_by_one ? 1 : 0;
    weapon.parameter = drops;
    put_word(weapon, 0x40, spacing);
    put_word(weapon, 0x44, drop_speed);
    put_word(weapon, 0x4C, std::to_underlying(drop));
    return weapon;
}

// Team 1's worm calls strikes in over the 64 pixel square test map, with
// handles to give and the projectiles' launcher; gravity pulls 16 pixels a
// frame squared.
struct Range : TestWorld {
    Range() : TestWorld({1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
        launcher = state.objects.add(root, listener);

        for (std::uint32_t slot = 0; slot < 8; ++slot) {
            state.data.handles.free_slots[slot] = 10 + slot;
        }

        state.data.handles.free_slot_count = 8;
        state.setup.map_width = 64;
        state.world.water.gravity = 0x100000;
    }

    ObjectId launcher = NO_OBJECT;

    // The strike called in at the target (x, y), flying at `speed` pixels a
    // frame across.
    void call_in(const WeaponDef& weapon, std::int32_t x, std::int32_t y, std::int32_t speed = 1) {
        LaunchParams launch{};
        launch.team = 1;
        launch.worm = 1;
        launch.speed_x = px(speed);
        launch.target_x = px(x);
        launch.target_y = px(y);
        launch.bounce = 30;
        launch.fuse_ms = 3000;
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { launch_air_strike(delivery, weapon, launch); });
    }

    template <typename T>
    std::vector<ObjectId> all() {
        std::vector<ObjectId> found;

        for (const auto& node : state.objects) {
            if (!node.removed && std::holds_alternative<T>(node.kind)) {
                found.push_back(node.id);
            }
        }

        return found;
    }

    AirStrike* strike() {
        const auto strikes = all<AirStrike>();
        return strikes.empty() ? nullptr : &state.objects.get<AirStrike>(strikes.front());
    }

    void frame() {
        if (const auto strikes = all<AirStrike>(); !strikes.empty()) {
            deliver(strikes.front(), Message{.id = MessageId::FRAME});
        }
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

}  // namespace

TEST_CASE("a strike that drops all at once drops its row centred on the target and is gone", "[air strike]") {
    Range range;
    range.call_in(strike_weapon(AirStrikeDrop::MINES, 3, 10, false), 200, 20, 2);
    CHECK(range.strike() == nullptr);
    const auto mines = range.all<Mine>();
    REQUIRE(mines.size() == 3);
    const std::array expected{185, 195, 205};

    for (std::size_t index = 0; index < mines.size(); ++index) {
        CAPTURE(index);
        const Mine& mine = range.state.objects.get<Mine>(mines[index]);
        CHECK(range.state.objects.at(mines[index]).owner == range.launcher);
        CHECK(mine.block.launch.x == px(expected.at(index)));
        CHECK(mine.block.launch.y == px(-208));
        CHECK(mine.block.launch.speed_x == px(2));
        CHECK(mine.block.launch.team == 1);
        CHECK(mine.block.never_dud == 1);
    }

    CHECK(range.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a strike flying across starts its drops within its reach of the target, then flies off", "[air strike]") {
    for (const std::int32_t version : {266, 265}) {
        CAPTURE(version);
        Range range;
        range.state.settings.logic_version = version;
        // The match's rule, as the participants set it.
        range.state.setup.cluster_drop_keeps_countdown = version >= 266 ? 0 : 1;
        // Gravity of 16 px: a drop falls 240 px in five frames, drifting 5 px.
        range.call_in(strike_weapon(AirStrikeDrop::MINES, 2, 10, true), 200, 20, 1);
        AirStrike* strike = range.strike();
        REQUIRE(strike != nullptr);
        CHECK(strike->block.x == px(200 - 1024));
        CHECK(strike->block.y == px(-208));
        CHECK(strike->block.drop_reach == px(15).raw());
        std::int32_t frames = 0;
        while (range.all<Mine>().empty() && frames < 200) {
            range.frame();
            ++frames;
        }

        REQUIRE(range.all<Mine>().size() == 1u);
        strike = range.strike();
        REQUIRE(strike != nullptr);
        // The first drop came within 15 px; it then moved on 10 px.
        CHECK(strike->block.x == px(200 - 4));
        CHECK(strike->block.weapon.drops == 1);
        CHECK(strike->block.age == frames * 0x4000);
        range.frame();
        CHECK(range.all<Mine>().size() == 2u);

        // Past the map's right side and 1024 px more it is gone, holding
        // the physics while the rule is clear (from logic version 266).
        while (range.strike()->block.x <= px(64 + 1024) && frames < 400) {
            range.frame();
            ++frames;
        }

        range.state.data.frame.physics_countdown = 0;
        range.frame();
        CHECK(range.strike() == nullptr);
        CHECK(range.state.data.frame.physics_countdown == (version >= 266 ? 12 : 0));
    }
}

TEST_CASE("a strike flying left is gone 1024 px past the map's left side; one that does not move never is",
          "[air strike]") {
    Range left;
    left.call_in(strike_weapon(AirStrikeDrop::MINES, 0, 10, true), 20, 20, -50);
    AirStrike* strike = left.strike();
    REQUIRE(strike != nullptr);
    strike->block.over_target = 1;
    strike->block.x = px(-1023);
    left.frame();
    REQUIRE(left.strike() != nullptr);
    left.frame();
    CHECK(left.strike() == nullptr);
    Range still;
    still.call_in(strike_weapon(AirStrikeDrop::MINES, 0, 10, true), 20, 20, 0);
    REQUIRE(still.strike() != nullptr);
    still.strike()->block.over_target = 1;
    still.strike()->block.x = px(-5000);
    still.frame();
    CHECK(still.strike() != nullptr);
}

TEST_CASE("a strike's reach is at least four thirds of its spacing; drifting shots take just that", "[air strike]") {
    // A target above the strike's height: no fall, no drift.
    Range high;
    high.call_in(strike_weapon(AirStrikeDrop::MINES, 1, 30, true), 20, -300);
    CHECK(high.strike()->block.drop_reach == px(40).raw());
    // Shots that feel the wind drift by it instead.
    Range windy;
    WeaponDef shots = strike_weapon(AirStrikeDrop::SHOTS, 6, 30, true);
    put_word(shots, 0x90, 100);
    windy.call_in(shots, 20, 20);
    CHECK(windy.strike()->block.drop_reach == px(40).raw());
    // Mines with no wind flag at the same place drift as they fall.
    Range calm;
    calm.call_in(strike_weapon(AirStrikeDrop::SHOTS, 6, 30, true), 20, 20);
    CHECK(calm.strike()->block.drop_reach == px(90 + 5).raw());
}

TEST_CASE("under a negative gravity a strike's drops fall the wrong way until their height wraps round",
          "[air strike]") {
    // Rising 16 pixels a frame squared from 208 above the top, a drop's height
    // passes -32768 pixels in the 64th frame and wraps round to 32000 and more,
    // past the target, as WA.exe counts it: 64 pixels of drift.
    Range rising;
    rising.state.world.water.gravity = -0x100000;
    rising.call_in(strike_weapon(AirStrikeDrop::SHOTS, 6, 30, true), 20, 20);
    REQUIRE(rising.strike() != nullptr);
    CHECK(rising.strike()->block.drop_reach == px(90 + 64).raw());
    CHECK(rising.state.deviations.taken.empty());
}

TEST_CASE("a strike whose drops never reach the target's height is called off where WA.exe hangs", "[air strike]") {
    // Without gravity, and under one of 2 pixels a frame squared upwards with
    // the target 32767 pixels down (its height comes round every 65536 frames
    // without getting there), WA.exe's loop never ends.
    for (const auto& [gravity, target_y] : {std::pair{0, 20}, std::pair{-0x20000, 32767}}) {
        CAPTURE(gravity);
        Range floating;
        floating.state.world.water.gravity = gravity;
        floating.call_in(strike_weapon(AirStrikeDrop::MINES, 1, 30, true), 20, target_y);
        CHECK(floating.state.deviations.taken == std::vector{Deviation::STRIKE_NEVER_FALLS});
        CHECK(floating.all<AirStrike>().empty());
        CHECK(floating.all<Mine>().empty());
        CHECK(floating.state.unported.parts.empty());
    }
}

TEST_CASE("a strike's shots are its weapon's own drop settings, and the load still counts", "[air strike]") {
    Range range;
    range.call_in(strike_weapon(AirStrikeDrop::SHOTS, 2, 10, false), 200, 20);
    CHECK(range.all<Projectile>().size() == 2u);

    for (const std::int32_t version : {59, 60}) {
        CAPTURE(version);
        Range full;
        full.state.settings.logic_version = version;
        full.state.transient.weapon_load = 699;
        full.call_in(strike_weapon(AirStrikeDrop::SHOTS, 1, 10, false), 200, 20);
        CHECK(full.all<Projectile>().empty());
        CHECK(full.state.data.random.game_state == (version < 60 ? GameState::FAULT : GameState::PLAYING));
    }
}

TEST_CASE("a strike of drop kind 1 drops strike worms of the calling worm, moving at its drop speed", "[air strike]") {
    Range range;
    range.state.setup.glyphs[148] = GlyphTiming{.speed = 0, .wraps = 0, .divisor = 1};
    range.call_in(strike_weapon(AirStrikeDrop::STRIKE_WORMS, 2, 10, false, 50), 200, 20, 2);
    const auto worms = range.all<StrikeWorm>();
    REQUIRE(worms.size() == 2);
    const std::array expected{190, 200};

    for (std::size_t index = 0; index < worms.size(); ++index) {
        CAPTURE(index);
        const StrikeWorm& worm = range.state.objects.get<StrikeWorm>(worms[index]);
        CHECK(range.state.objects.at(worms[index]).owner == range.launcher);
        CHECK(worm.block.team == 1);
        CHECK(worm.block.slot == 1);
        CHECK(worm.entity.block.x == px(expected.at(index)));
        CHECK(worm.entity.block.y == px(-208));
        CHECK(worm.entity.block.speed_x == px(4));
        CHECK(worm.entity.block.speed_y == Fixed());
    }

    CHECK(range.state.unported.parts.empty());
}

TEST_CASE("a strike of an unknown drop kind drops nothing", "[air strike]") {
    Range odd;
    odd.call_in(strike_weapon(static_cast<AirStrikeDrop>(3), 1, 10, false), 200, 20);
    CHECK(odd.state.unported.parts.empty());
    CHECK(odd.strike() == nullptr);
}

TEST_CASE("a strike needs the launcher to be called in and to drop", "[air strike]") {
    Range bare;
    bare.state.objects.get<EventListener>(bare.launcher).keys.second = 0;
    bare.call_in(strike_weapon(AirStrikeDrop::MINES, 1, 10, false), 200, 20);
    CHECK(bare.noted("a strike without its launcher"));
    Range lost;
    lost.call_in(strike_weapon(AirStrikeDrop::MINES, 1, 10, true), 200, 20);
    REQUIRE(lost.strike() != nullptr);
    lost.strike()->block.over_target = 1;
    lost.state.objects.get<EventListener>(lost.launcher).keys.second = 0;
    lost.frame();
    CHECK(lost.noted("a strike's drop without its launcher"));
}

TEST_CASE("a strike takes no message but its frame", "[air strike]") {
    Range range;
    range.call_in(strike_weapon(AirStrikeDrop::MINES, 1, 10, true), 200, 20);
    const Fixed x = range.strike()->block.x;
    range.deliver(range.all<AirStrike>().front(), Message{.id = MessageId::RENDER});
    CHECK(range.strike()->block.x == x);
}

TEST_CASE("a strike called in queues its weapon's sound, AIR_STRIKE following the strike", "[air strike]") {
    struct Case {
        std::int32_t sound;
        bool follows;
    };

    for (const Case& test : {Case{52, true}, Case{0x10, false}, Case{0, false}}) {
        CAPTURE(test.sound);
        Range range;
        WeaponDef weapon = strike_weapon(AirStrikeDrop::MINES, 3, 10, true);
        put_word(weapon, 0x48, test.sound);
        range.call_in(weapon, 200, 20, 2);
        const auto queued = range.events.told<SoundQueued>();
        REQUIRE(queued.size() == (test.sound != 0 ? 1U : 0U));

        if (queued.empty()) {
            continue;
        }

        CHECK(queued[0].sound == wh::ids::Sound{static_cast<wh::ids::EffectSample>(test.sound)});
        CHECK(queued[0].priority == 8);
        CHECK(queued[0].source.from == (test.follows ? Heard::OBJECT : Heard::SCREEN));

        if (test.follows) {
            CHECK(queued[0].source.object == range.all<AirStrike>().front());
        }
    }
}
