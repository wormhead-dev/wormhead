// SPDX-License-Identifier: GPL-3.0-or-later
// The Baseball Bat's strike (weapons/baseball_bat.cc) and the Prod's
// (weapons/prod.cc).
#include <weapons/baseball_bat.hh>
#include <weapons/launch.hh>
#include <weapons/prod.hh>
#include <weapons/weapon_settings.hh>

#include <wh/math/angle.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

// Worm 1 of team 1 at (20, 30) facing right; worm 1 of team 2 rests at
// (`enemy_x`, 30) with 100 health; control rules `rules`.
class Batting : public TestWorld {
public:
    explicit Batting(std::int32_t enemy_x, std::uint8_t rules = 0) : TestWorld({1, 1}) {
        state.setup.control_rules = rules;
        place_worm(1, 1, 20, 30);
        place_worm(2, 1, enemy_x, 30);
        worm(1, 1).block.facing = 1;
        record(2, 1).health = 100;
    }

    EntityBlock& enemy() { return worm(2, 1).entity.block; }

    template <typename F>
    void as_worm(const F& f) {
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(delivery); });
    }
};

WeaponDef weapon(InPlaceType type, std::int32_t damage, std::int32_t strength, std::int32_t degrees = 0) {
    WeaponDef result{};
    result.aim_style = AimStyle::IN_PLACE;
    result.type = std::to_underlying(type);
    result.options = damage;
    result.parameter = strength;
    change_weapon_settings<ProdSettings>(result, [&](ProdSettings& prod) { prod.degrees = degrees; });
    return result;
}

LaunchParams launch_along(Fixed dx, Fixed dy) {
    LaunchParams launch{};
    launch.x = px(20);
    launch.y = px(30);
    launch.speed_x = dx;
    launch.speed_y = dy;
    return launch;
}

}  // namespace

TEST_CASE("the bat strikes what rests 26 pixels ahead along the launch, in tenths of its strength", "[baseball bat]") {
    for (const std::int32_t enemy_x : {46, 71, 72}) {
        CAPTURE(enemy_x);
        Batting field(enemy_x);
        const WeaponDef bat = weapon(InPlaceType::BASEBALL_BAT, 30, 50);
        field.as_worm([&](MatchDelivery& delivery) { launch_shot(delivery, bat, launch_along(px(1), px(-1))); });
        // Reaching 26 pixels each way of 46: up to 71.
        const bool struck = enemy_x < 72;
        CHECK((field.enemy().speed_x.raw() > 0) == struck);
        CHECK((field.enemy().speed_y.raw() < 0) == struck);
    }
}

TEST_CASE("from control rules 2 the bat reaches swinging worms, from 8 jumping ones", "[baseball bat]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{2, Layer::SWINGING_WORMS, true}, Case{1, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        CAPTURE(test.rules, test.layer);
        Batting field(46, test.rules);
        field.enemy().layer = test.layer;
        const WeaponDef bat = weapon(InPlaceType::BASEBALL_BAT, 30, 50);
        field.as_worm([&](MatchDelivery& delivery) { swing_bat(delivery, bat, launch_along(px(1), px(0))); });
        CHECK((field.enemy().speed_x.raw() > 0) == test.struck);
    }
}

TEST_CASE("the prod nudges what rests 6 pixels ahead at its angle", "[prod]") {
    for (const std::int32_t enemy_x : {26, 37, 38}) {
        CAPTURE(enemy_x);
        Batting field(enemy_x);
        const WeaponDef stick = weapon(InPlaceType::PROD, 0, 20, 90);
        field.as_worm([&](MatchDelivery& delivery) { launch_shot(delivery, stick, launch_along(px(1), px(0))); });
        // 26 plus 12 pixels each way: up to 37.
        CHECK((field.enemy().speed_x.raw() > 0) == (enemy_x < 38));
    }
}

TEST_CASE("from control rules 2 the prod reaches swinging worms, from 8 jumping ones", "[prod]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{2, Layer::SWINGING_WORMS, true}, Case{1, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        CAPTURE(test.rules, test.layer);
        Batting field(26, test.rules);
        field.enemy().layer = test.layer;
        const WeaponDef stick = weapon(InPlaceType::PROD, 0, 20, 45);
        field.as_worm([&](MatchDelivery& delivery) { prod(delivery, stick, launch_along(px(1), px(0))); });
        CHECK((field.enemy().speed_y.raw() < 0) == test.struck);
    }
}

TEST_CASE("the bat's blow is heard at the batter for what it strikes", "[baseball bat]") {
    for (const std::int32_t enemy_x : {46, 72}) {
        CAPTURE(enemy_x);
        Batting field(enemy_x);
        const WeaponDef bat = weapon(InPlaceType::BASEBALL_BAT, 30, 50);
        field.as_worm([&](MatchDelivery& delivery) { launch_shot(delivery, bat, launch_along(px(1), px(-1))); });
        const auto queued = field.events.told<SoundQueued>();
        REQUIRE(queued.size() == (enemy_x < 72 ? 1U : 0U));

        if (!queued.empty()) {
            CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::BASEBALL_BAT_IMPACT});
        }
    }
}
