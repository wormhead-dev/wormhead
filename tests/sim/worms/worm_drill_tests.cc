// SPDX-License-Identifier: GPL-3.0-or-later
// The Pneumatic Drill (worm_drill.cc): state PNEUMATIC_DRILL's entry and frame.
#include <worms/worm.hh>
#include <worms/worm_drill.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/sound.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::put_word;
using wh::sim::testing::px;
using wh::sim::testing::solid_at;

namespace {

constexpr auto DRILL = static_cast<std::size_t>(Weapon::PNEUMATIC_DRILL);
constexpr std::int32_t DRILL_GLYPH = 361;

// Team 1's worm at pixel (100, 100) of a landscape 256 x 256 solid from row
// 90 down, with the drill in hand: 12 damage, a push of 20 tenths at 90
// degrees, 1000 ms of drilling; the bite's cut shape is one pixel.
class Drill : public TestWorld {
public:
    Drill() : TestWorld({1, 1}) {
        for (auto& timing : state.setup.glyphs) {
            timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
        }

        state.settings.logic_version = 500;
        WeaponDef& weapon = state.setup.weapons[DRILL];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::PNEUMATIC_DRILL);
        weapon.options = 12;
        put_word(weapon, 0x3C, 20);
        put_word(weapon, 0x40, 90);
        put_word(weapon, 0x44, 1000);
        CollisionShape cut;
        cut.mask = testing::empty_mask(1, 1);
        testing::fill(cut.mask, 0, 0, 1, 1);
        state.setup.landscape_cuts[2] = cut;
        state.landscape.mask = testing::empty_mask(256, 256);
        state.landscape.clip_right = 256;
        state.landscape.clip_bottom = 256;
        solid(0, 90, 256, 256);
        place_worm(1, 1, 100, 100);
        place_worm(2, 1, 250, 20);
        Worm& driller = worm(1, 1);
        driller.block.weapon = DRILL;
        driller.block.facing = 1;
    }

    Worm& driller() { return worm(1, 1); }

    EntityBlock& body() { return worm(1, 1).entity.block; }

    void enter() {
        call(worm_id(1, 1),
             [&](auto&, MatchDelivery& delivery) { set_state(driller(), WormState::PNEUMATIC_DRILL, delivery); });
    }

    void tick() {
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { tick_drill(driller(), delivery); });
    }

    // Drilling with `ms` left.
    void drilling(std::int32_t ms = 1000) {
        body().state = std::to_underlying(WormState::PNEUMATIC_DRILL);
        driller().block.tool_ms = ms;
    }

    // The match generator's next `count` draws, without drawing them.
    std::array<std::uint32_t, 4> upcoming() {
        wh::math::MatchRandom random(state.data.random.match_random);
        std::array<std::uint32_t, 4> draws{};
        for (auto& draw : draws) {
            draw = random.next(state.data.frame.frame);
        }

        return draws;
    }

    // A match generator whose first draw bites (or not), from seed 1 on.
    void seed_bite(bool bite) {
        for (std::uint32_t seed = 1;; ++seed) {
            state.data.random.match_random = seed;

            if (((upcoming()[0] & 0xF0000U) < 0x50000U) == bite) {
                return;
            }
        }
    }
};

}  // namespace

TEST_CASE("the Pneumatic Drill starts the weapon's time and counts in the worm's record", "[drill]") {
    Drill driller;
    driller.record(1, 1).teleports = 4;
    driller.enter();
    REQUIRE(state_of(driller.driller()) == WormState::PNEUMATIC_DRILL);
    CHECK(driller.driller().block.tool_ms == 1000);
    CHECK(driller.driller().animation.glyph == DRILL_GLYPH);
    CHECK(driller.record(1, 1).teleports == 7);
}

TEST_CASE("from logic version 53 a drill at rest is given the least speed down", "[drill]") {
    struct Case {
        std::int32_t version;
        std::int32_t speed_x;
        std::int32_t expected_y;
    };

    for (const Case& test : {Case{53, 0, 1}, Case{52, 0, 0}, Case{53, 5, 0}}) {
        CAPTURE(test.version, test.speed_x);
        Drill driller;
        driller.state.settings.logic_version = test.version;
        driller.body().speed_x = Fixed::from_raw(test.speed_x);
        driller.enter();
        CHECK(driller.body().speed_y.raw() == test.expected_y);
        CHECK(driller.body().speed_x.raw() == test.speed_x);
    }
}

TEST_CASE("the drill bites five times in sixteen, a pixel hole jittered behind the worm", "[drill]") {
    for (const bool bite : {true, false}) {
        CAPTURE(bite);
        Drill driller;
        driller.drilling();
        driller.seed_bite(bite);
        const std::array<std::uint32_t, 4> draws = driller.upcoming();
        driller.tick();
        CHECK(driller.driller().block.tool_ms == 980);

        if (!bite) {
            continue;
        }

        const std::int32_t x = px(100).raw() + 3 * (static_cast<std::int32_t>(draws[1] & 0xFFFF) - 0x8000) - (1 << 17);
        const std::int32_t y = static_cast<std::int32_t>(draws[2] & 0xFFFF) + px(100).raw();
        CHECK_FALSE(solid_at(driller.state, x >> 16, y >> 16));
    }
}

TEST_CASE("a drill asked to bite at once bites, and a strike notes the frame", "[drill]") {
    Drill driller;
    driller.drilling();
    driller.seed_bite(false);
    driller.driller().block.last_hit_frame = -1;
    driller.state.data.frame.frame = 77;
    // Team 2's worm right where the drill bites.
    driller.place_worm(2, 1, 100, 100);
    driller.tick();
    CHECK(driller.driller().block.last_hit_frame == 77);
    // 90 degrees at 20 tenths: across, one way or the other.
    CHECK(driller.worm(2, 1).entity.block.speed_x.raw() != 0);
    // Nothing struck: the frame stays as it was.
    Drill missed;
    missed.drilling();
    missed.driller().block.last_hit_frame = -1;
    missed.tick();
    CHECK(missed.driller().block.last_hit_frame == 0);
}

TEST_CASE("from control rules 3 the drill reaches swinging worms, from 8 jumping ones", "[drill]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{3, Layer::SWINGING_WORMS, true}, Case{2, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        CAPTURE(test.rules, test.layer);
        Drill driller;
        driller.state.setup.control_rules = test.rules;
        driller.drilling();
        driller.driller().block.last_hit_frame = -1;
        EntityBlock& enemy = driller.place_worm(2, 1, 100, 100);
        enemy.layer = test.layer;
        driller.tick();
        CHECK((enemy.speed_x.raw() != 0) == test.struck);
    }
}

TEST_CASE("a drill with a weapon past the table drills by the empty definition", "[drill]") {
    Drill driller;
    driller.driller().block.weapon = 999;
    driller.enter();
    CHECK(driller.driller().block.tool_ms == 0);
}

TEST_CASE("the drill's push across carries the worm's own speed when the scheme says so", "[drill]") {
    std::array<std::int32_t, 2> pushed{};

    for (const bool carries : {true, false}) {
        CAPTURE(carries);
        Drill driller;
        driller.state.settings.drill_push_carries_speed = carries;
        driller.drilling();
        driller.driller().block.last_hit_frame = -1;
        driller.body().speed_x = Fixed::from_int(50);
        driller.place_worm(2, 1, 100, 100);
        driller.tick();
        pushed[carries ? 0 : 1] = driller.worm(2, 1).entity.block.speed_x.raw();
    }

    CHECK(pushed[0] - pushed[1] == 50 * 0x10000);
}

TEST_CASE("the drill stops when its time runs out", "[drill]") {
    Drill driller;
    driller.drilling(20);
    driller.tick();
    CHECK(state_of(driller.driller()) == WormState::IDLE);
    Drill going;
    going.drilling(40);
    going.tick();
    CHECK(state_of(going.driller()) == WormState::PNEUMATIC_DRILL);
}

TEST_CASE("the frame runs the drill's frame", "[drill]") {
    Drill driller;
    driller.drilling();
    driller.deliver(driller.worm_id(1, 1), Message{.id = MessageId::FRAME});
    CHECK(driller.driller().block.tool_ms == 980);
}

TEST_CASE("the drill's loop starts silent and is heard while the ground is 8 pixels below", "[drill]") {
    struct Case {
        std::int32_t y;
        std::int32_t volume;
    };

    for (const Case& test : {Case{100, 0x10000}, Case{30, 0}}) {
        CAPTURE(test.y);
        Drill driller;
        driller.place_worm(1, 1, 100, test.y);
        driller.drilling();
        driller.seed_bite(false);
        driller.tick();
        const SoundSlot action{.owner = driller.worm_id(1, 1), .field = 3};
        const auto started = driller.events.told<SoundStarted>();
        REQUIRE(started.size() == 1);
        CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::DRILL});
        CHECK(started[0].slot == action);
        CHECK(started[0].loop);
        CHECK(started[0].unless_held);
        CHECK(started[0].volume.raw() == 0);
        CHECK(driller.events.told<SoundLevelSet>() ==
              std::vector{SoundLevelSet{.slot = action, .volume = Fixed::from_raw(test.volume)}});
    }
}

TEST_CASE("the drill's bite that strikes a worm queues its impact at the driller", "[drill]") {
    Drill driller;
    driller.drilling();
    driller.seed_bite(false);
    driller.driller().block.last_hit_frame = -1;
    driller.place_worm(2, 1, 100, 100);
    driller.tick();
    const auto queued = driller.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::DRILL_IMPACT});
    CHECK(queued[0].priority == 3);
    CHECK(queued[0].source.object == driller.worm_id(1, 1));
}
