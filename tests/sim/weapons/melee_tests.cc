// SPDX-License-Identifier: GPL-3.0-or-later
// The strike of a close-combat weapon (weapons/melee.cc).
#include <weapons/melee.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr std::uint32_t WORM_LAYERS = layer_bit(Layer::STANDING_WORMS) | layer_bit(Layer::MOVING_WORMS);

// Worm 1 of team 1 at (20, 30) strikes; worm 1 of team 2 stands at
// (`x`, 30).
TestWorld two_worms(std::int32_t x) {
    TestWorld world({1, 1});
    world.place_worm(1, 1, 20, 30);
    world.place_worm(2, 1, x, 30);
    return world;
}

// A strike from (20, 30) reaching 16 by 30 pixels, of 20 damage and a push
// up and right.
Strike blow(std::uint32_t layers = WORM_LAYERS, bool at_rest_only = true) {
    return Strike{.x = Fixed::from_int(20),
                  .y = Fixed::from_int(30),
                  .reach_x = 0x100000,
                  .reach_y = 0x1E0000,
                  .damage = 20,
                  .dx = 0x20000,
                  .dy = -0x30000,
                  .kind = PushKind::FIRE_PUNCH,
                  .layers = layers,
                  .at_rest_only = at_rest_only};
}

bool strike_from(TestWorld& world, const Strike& strike_made) {
    bool result = false;
    world.call(world.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { result = strike(delivery, strike_made); });
    return result;
}

}  // namespace

TEST_CASE("a strike reaches what rests within its reach on the struck layers", "[melee]") {
    TestWorld world = two_worms(30);
    CHECK(strike_from(world, blow()));
    // The whole damage, the push as given, the striker spared.
    CHECK(world.record(2, 1).health == 80);
    CHECK(world.worm(2, 1).entity.block.speed_x.raw() > 0);
    CHECK(world.record(1, 1).health == 100);
    CHECK(world.worm(1, 1).entity.block.speed_x.raw() == 0);

    // Out of reach sideways, then up or down.
    TestWorld far = two_worms(36);
    CHECK_FALSE(strike_from(far, blow()));
    TestWorld above = two_worms(25);
    above.worm(2, 1).entity.block.y = Fixed::from_int(60);
    CHECK_FALSE(strike_from(above, blow()));
    // Off the struck layers; the landscape's never.
    TestWorld other = two_worms(30);
    CHECK_FALSE(strike_from(other, blow(layer_bit(Layer::GRAVESTONES) | layer_bit(Layer::LANDSCAPE))));
}

TEST_CASE("striking only what rests passes over moving worms, from control rules 2 not swinging ones", "[melee]") {
    TestWorld moving = two_worms(30);
    moving.worm(2, 1).entity.block.speed_y = Fixed::from_int(1);
    CHECK_FALSE(strike_from(moving, blow()));
    // From control rules 2 too, when it is not swinging.
    moving.state.settings.control_rules = 2;
    CHECK_FALSE(strike_from(moving, blow()));

    for (const std::uint8_t rules : {std::uint8_t{1}, std::uint8_t{2}}) {
        CAPTURE(rules);
        TestWorld swinging = two_worms(30);
        swinging.state.settings.control_rules = rules;
        EntityBlock& block = swinging.worm(2, 1).entity.block;
        block.layer = Layer::SWINGING_WORMS;
        block.speed_y = Fixed::from_int(1);
        CHECK(strike_from(swinging, blow(layer_bit(Layer::SWINGING_WORMS))) == (rules >= 2));
    }

    for (const auto& [drowned, active, accelerated] :
         {std::tuple{1u, 0, 0}, std::tuple{0u, 1, 0}, std::tuple{0u, 0, 1}}) {
        TestWorld busy = two_worms(30);
        EntityBlock& block = busy.worm(2, 1).entity.block;
        block.drowned = drowned;
        block.active_this_tick = active;
        block.accelerated = accelerated;
        CHECK_FALSE(strike_from(busy, blow()));
    }
}

TEST_CASE("a fading strike hurts less with the distance and pushes the striker back", "[melee]") {
    TestWorld world = two_worms(30);
    CHECK(strike_from(world, blow(WORM_LAYERS, false)));
    // 10 pixels away: 46 - (10 - 4) of 46.
    CHECK(world.record(2, 1).health == 100 - 20 * 40 / 46);
    // The striker in its own reach takes the push reversed and the whole
    // damage.
    CHECK(world.record(1, 1).health == 80);
    CHECK(world.worm(1, 1).entity.block.speed_x.raw() < 0);
    CHECK(world.worm(2, 1).entity.block.speed_x.raw() > 0);
    // A strike of reach under a pixel divides by zero in WA.exe.
    TestWorld tiny = two_worms(20);
    Strike small = blow(WORM_LAYERS, false);
    small.reach_x = 0x4000;
    small.reach_y = 0x4000;
    CHECK_FALSE(strike_from(tiny, small));
    CHECK(std::ranges::find(tiny.state.unported.parts, std::string_view("a fading strike of reach under a pixel")) !=
          tiny.state.unported.parts.end());
}

TEST_CASE("the scheme's phasing lets a side's worms through its strikes", "[melee]") {
    TestWorld enemy = two_worms(30);
    enemy.state.settings.enemy_phasing = Phasing::DAMAGE;
    CHECK_FALSE(strike_from(enemy, blow()));
    TestWorld ally = two_worms(30);
    ally.set_alliance(2, 0);
    ally.state.settings.friendly_phasing = Phasing::DAMAGE;
    CHECK_FALSE(strike_from(ally, blow()));
    // What no team owns is struck whatever the phasing.
    TestWorld stone = two_worms(60);
    stone.state.settings.enemy_phasing = Phasing::DAMAGE;
    stone.add_stone(25, 30);
    CHECK(strike_from(stone, blow(layer_bit(Layer::GRAVESTONES))));
}

TEST_CASE("an emptied slot of the world's list is passed over", "[melee]") {
    TestWorld world = two_worms(30);
    REQUIRE(world.state.world.entities.empty_slot(world.worm_id(2, 1)));
    CHECK_FALSE(strike_from(world, blow()));
}

TEST_CASE("a strike's sound is queued at the striker for each entity struck", "[melee]") {
    TestWorld world = two_worms(30);
    Strike sounded = blow();
    sounded.hit_sound = wh::ids::EffectSample::VIKING_AXE_IMPACT;
    CHECK(strike_from(world, sounded));
    const auto queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::VIKING_AXE_IMPACT});
    CHECK(queued[0].priority == 3);
    CHECK(queued[0].source.object == world.worm_id(1, 1));
    // Nothing struck, nothing heard.
    TestWorld far = two_worms(36);
    CHECK_FALSE(strike_from(far, sounded));
    CHECK(far.events.told<SoundQueued>().empty());
}

TEST_CASE("a strike puffs where it strikes for each entity struck", "[melee]") {
    TestWorld world = two_worms(30);
    Strike puffed = blow();
    puffed.hit_puff = 79;
    CHECK(strike_from(world, puffed));
    CHECK(world.events.told<StrikePuffed>() ==
          std::vector{StrikePuffed{.x = Fixed::from_int(20), .y = puffed.y, .sprite = 79}});
    // None without its sprite.
    TestWorld plain = two_worms(30);
    CHECK(strike_from(plain, blow()));
    CHECK(plain.events.told<StrikePuffed>().empty());
}
