// SPDX-License-Identifier: GPL-3.0-or-later
// The Fire Punch (worm_fire_punch.cc): state FIRE_PUNCH's entry and frame.
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_fire_punch.hh>

#include <wh/sim/events/effects_thrown.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::put_word;
using wh::sim::testing::solid_at;

namespace {

constexpr auto PUNCH = static_cast<std::size_t>(Weapon::FIRE_PUNCH);

// A cut shape of one pixel at its hotspot.
CollisionShape pixel_cut() {
    CollisionShape shape;
    shape.mask = testing::empty_mask(1, 1);
    testing::fill(shape.mask, 0, 0, 1, 1);
    return shape;
}

// Worm 1 of team 1 at (20, 40) with the Fire Punch in hand: 30 damage, a
// rise of 100 percent, a push of 50 tenths at 90 degrees; worm 1 of team 2
// rests at (30, 40). The landscape is solid all over.
TestWorld puncher(std::int32_t enemy_x = 30) {
    TestWorld world({1, 1});
    for (auto& timing : world.state.setup.glyphs) {
        timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
    }

    WeaponDef& weapon = world.state.setup.weapons[PUNCH];
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::FIRE_PUNCH);
    weapon.options = 30;
    weapon.parameter = 90;
    put_word(weapon, 0x40, 50);
    put_word(weapon, 0x44, 100);
    world.state.setup.landscape_cuts[3] = pixel_cut();
    testing::fill(world.state.landscape.mask, 0, 0, 64, 64);
    world.state.landscape.clip_right = 64;
    world.state.landscape.clip_bottom = 64;
    world.place_worm(1, 1, 20, 40);
    world.place_worm(2, 1, enemy_x, 40);
    Worm& worm = world.worm(1, 1);
    worm.block.weapon = PUNCH;
    worm.block.facing = 1;
    return world;
}

template <typename F>
void as_worm(TestWorld& world, const F& f) {
    Worm& worm = world.worm(1, 1);
    world.call(world.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(worm, delivery); });
}

void tick(TestWorld& world) {
    as_worm(world, [](Worm& worm, MatchDelivery& delivery) { tick_fire_punch(worm, delivery); });
}

}  // namespace

TEST_CASE("the punch throws the worm up by its rise and cuts the way above it", "[fire punch]") {
    TestWorld world = puncher();
    Worm& worm = world.worm(1, 1);
    worm.entity.block.speed_x = Fixed::from_int(3);
    as_worm(world, [](Worm& punching, MatchDelivery& delivery) { enter_fire_punch(punching, delivery); });
    CHECK(worm.entity.block.speed_x == Fixed{});
    CHECK(worm.entity.block.speed_y == Fixed::from_int(-6));
    CHECK(animation_frame(worm.animation).glyph == 512);
    // Six pixels up from (20, 40).
    CHECK_FALSE(solid_at(world.state, 20, 34));
    CHECK(solid_at(world.state, 20, 40));
    // A frontend hears the cut.
    CHECK(world.events.told<LandCut>() == std::vector{LandCut{.type = 3, .x = 20, .y = 34}});

    // A rise of nothing cuts nothing.
    TestWorld still = puncher();
    put_word(still.state.setup.weapons[PUNCH], 0x44, 0);
    as_worm(still, [](Worm& punching, MatchDelivery& delivery) { enter_fire_punch(punching, delivery); });
    CHECK(still.worm(1, 1).entity.block.speed_y == Fixed{});
    CHECK(solid_at(still.state, 20, 40));
}

TEST_CASE("rising, the punch strikes what rests ahead of it, with four draws of the second generator", "[fire punch]") {
    TestWorld world = puncher();
    Worm& worm = world.worm(1, 1);
    worm.entity.block.speed_y = Fixed::from_int(-6);
    const std::uint32_t before = world.state.data.random.secondary_random;
    tick(world);
    CHECK(world.state.data.random.secondary_random != before);
    // Its spark is thrown from the worm with the draws to come.
    CHECK(world.events.told<SparkThrown>() ==
          std::vector{SparkThrown{.x = Fixed::from_int(20), .y = Fixed::from_int(40), .secondary_random = before}});
    // At 90 degrees the push is all sideways: 50 / 10 pixels.
    const EntityBlock& struck = world.worm(2, 1).entity.block;
    CHECK(struck.speed_x.raw() > 0);
    CHECK(world.record(2, 1).health == 70);
    CHECK(state_of(worm) != WormState::RECOIL);
    // The way above is cut.
    CHECK_FALSE(solid_at(world.state, 20, 34));

    // Facing left it strikes to the left.
    TestWorld left = puncher(10);
    left.worm(1, 1).block.facing = -1;
    left.worm(1, 1).entity.block.speed_y = Fixed::from_int(-6);
    tick(left);
    CHECK(left.worm(2, 1).entity.block.speed_x.raw() < 0);
    // Falling, it throws none.
    TestWorld falling = puncher();
    falling.worm(1, 1).entity.block.speed_y = Fixed::from_int(1);
    tick(falling);
    CHECK(falling.events.told<SparkThrown>().empty());
    CHECK(left.record(2, 1).health == 70);
}

TEST_CASE("the punch strikes swinging worms from control rules 3 and jumping ones from 8", "[fire punch]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case test : {Case{2, Layer::SWINGING_WORMS, false}, Case{3, Layer::SWINGING_WORMS, true},
                            Case{7, Layer::JUMPING_WORMS, false}, Case{8, Layer::JUMPING_WORMS, true}}) {
        CAPTURE(test.rules, test.layer);
        TestWorld world = puncher();
        world.state.setup.control_rules = test.rules;
        world.worm(2, 1).entity.block.layer = test.layer;
        world.worm(1, 1).entity.block.speed_y = Fixed::from_int(-6);
        tick(world);
        CHECK((world.record(2, 1).health == 70) == test.struck);
    }
}

TEST_CASE("falling, the punch turns to its falling sprite and strikes nothing", "[fire punch]") {
    TestWorld world = puncher();
    Worm& worm = world.worm(1, 1);
    worm.entity.block.speed_y = Fixed::from_int(2);
    tick(world);
    CHECK(animation_frame(worm.animation).glyph == 283);
    CHECK(world.record(2, 1).health == 100);
    // Already falling, the sprite is left as it is.
    worm.animation.glyph = 283;
    const std::int32_t tail = worm.animation.tail;
    tick(world);
    CHECK(worm.animation.tail == tail);
}

TEST_CASE("come to rest, the punch recoils; from logic version 95 the slope is measured", "[fire punch]") {
    for (const std::int32_t version : {94, 95}) {
        CAPTURE(version);
        TestWorld world = puncher();
        world.state.settings.logic_version = version;
        Worm& worm = world.worm(1, 1);
        worm.block.probe_ground = 0;
        tick(world);
        CHECK(state_of(worm) == WormState::RECOIL);
        CHECK(worm.block.probe_ground == (version >= 95 ? 1u : 0u));
    }
}

TEST_CASE("a Fire Punch without the weapon in hand is reported", "[fire punch]") {
    TestWorld world = puncher();
    world.worm(1, 1).block.weapon = 0;
    as_worm(world, [](Worm& punching, MatchDelivery& delivery) { enter_fire_punch(punching, delivery); });
    CHECK(noted(world.state, "a Fire Punch without the weapon in hand"));
    TestWorld rising = puncher();
    rising.worm(1, 1).block.weapon = 0;
    rising.worm(1, 1).entity.block.speed_y = Fixed::from_int(-6);
    tick(rising);
    CHECK(noted(rising.state, "a Fire Punch without the weapon in hand"));
    CHECK(rising.record(2, 1).health == 100);
}
