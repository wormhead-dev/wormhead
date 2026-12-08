// SPDX-License-Identifier: GPL-3.0-or-later
// A homing shot (weapons/homing_shot.cc): its delay and lock, its turn
// toward the target and the pigeon's way round the landscape.
#include <weapons/homing_shot.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_settings.hh>

#include <wh/math/distance.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

ShotConfig homing(Homing mode, std::int32_t delay_ms, std::int32_t left_ms) {
    ShotConfig shot{};
    shot.flight = Flight::HOMING;
    shot.fuse_ms = 5000;
    shot.bounce_explosion_push = std::to_underlying(mode);
    shot.bounce_explosion_size = delay_ms;
    shot.bounce_explosion_variance = left_ms;
    return shot;
}

WeaponDef weapon_of(const ShotConfig& shot) {
    WeaponDef weapon{};
    weapon.parameter = static_cast<std::int32_t>(testing::PIXEL_SHAPE);
    change_weapon_settings<LaunchSettings>(weapon, [&](LaunchSettings& launch) { launch.shots.first_shot = shot; });
    return weapon;
}

// An empty landscape 512 x 256 in a map 1920 pixels wide, the listener the
// shots go under, and teams 1 and 2.
class Sky : public TestWorld {
public:
    Sky() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        state.objects.add(root, listener);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slot_count = 1;
        state.setup.map_width = 1920;
        state.setup.side_limit = 2000;
        state.landscape.mask = testing::empty_mask(512, 256);
    }

    // Team `team` fires `shot` from pixel (100, 100) at (target_x, 100),
    // moving at (speed_x, 0) pixels a frame.
    ObjectId fire(const ShotConfig& shot, std::int32_t target_x, std::int32_t speed_x = 0, std::int32_t team = 1) {
        LaunchParams launch{};
        launch.team = team;
        launch.worm = 1;
        launch.x = px(100);
        launch.y = px(100);
        launch.speed_x = px(speed_x);
        launch.target_x = px(target_x);
        launch.target_y = px(100);
        const std::size_t before = state.objects.size();
        call(worm_id(1, 1),
             [&](auto&, MatchDelivery& delivery) { launch_projectile(delivery, weapon_of(shot), launch); });
        REQUIRE(state.objects.size() > before);
        return std::prev(state.objects.end())->id;
    }

    Projectile& projectile(ObjectId id) { return state.objects.get<Projectile>(id); }

    ProjectileBlock& block(ObjectId id) { return projectile(id).block; }

    EntityBlock& body(ObjectId id) { return projectile(id).entity.block; }

    void home(ObjectId id) {
        call(id, [&](auto&, MatchDelivery& delivery) { wh::sim::home(projectile(id), delivery); });
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

}  // namespace

TEST_CASE("a homing shot waits out its delay, and then its team hears it lock on", "[homing shot]") {
    for (const std::int32_t team : {1, 0}) {
        INFO("team " << team);
        Sky sky;
        const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 30, 100), 400, 0, team);
        sky.home(id);
        CHECK(sky.block(id).shot.bounce_explosion_size == 10);
        CHECK(sky.team(1).block.crate_pinged == 0);
        sky.home(id);
        CHECK(sky.block(id).shot.bounce_explosion_size == 0);
        CHECK(sky.team(1).block.crate_pinged == (team == 1 ? 1 : 0));
        // The frame that ends the delay does not home yet.
        CHECK(sky.block(id).homing_started == 0);
        CHECK(sky.block(id).shot.bounce_explosion_variance == 100);
    }
}

TEST_CASE("a homing shot pulls toward its target, harder the nearer it is, for its homing time", "[homing shot]") {
    Sky sky;
    const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 0, 40), 1000);
    sky.home(id);
    // 900 pixels away (the match's metric keeps eight significant bits) in a
    // map 1920 wide: a pull of (1920 - 900) / 1920 of a pixel along the unit
    // vector, doubled.
    Fixed toward_x = px(900);
    Fixed toward_y;
    const std::int32_t length = wh::math::normalize(toward_x, toward_y, sky.state.settings.logic_version).raw();
    const std::int32_t share = (1920 * 0x10000 - length) / 1920;
    const auto pull = static_cast<std::int32_t>(2 * ((std::int64_t{share} * toward_x.raw()) >> 16));
    CHECK(sky.block(id).homing_started == 1);
    CHECK(sky.block(id).homing_speed_x == pull);
    CHECK(sky.block(id).homing_speed_y == 0);
    CHECK(sky.body(id).speed_x.raw() == pull);
    CHECK(sky.block(id).shot.bounce_explosion_variance == 20);
    sky.home(id);
    CHECK(sky.body(id).speed_x.raw() == 2 * pull);
    // Its time is up: it stops homing.
    CHECK(sky.block(id).shot.bounce_explosion_variance == 0);
    CHECK(sky.block(id).homing_started == 0);
    sky.home(id);
    CHECK(sky.body(id).speed_x.raw() == 2 * pull);
}

TEST_CASE("a homing shot's pull is at least a quarter of the most, and none on its target", "[homing shot]") {
    for (const std::int32_t target : {1700, 100}) {
        INFO("target " << target);
        Sky sky;
        const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 0, 40), target);
        sky.home(id);
        CHECK(sky.body(id).speed_x.raw() == (target == 100 ? 0 : 2 * (480 * 0x10000 / 1920)));
    }
}

TEST_CASE("a homing shot flies at most 16 pixels a frame, keeping its direction", "[homing shot]") {
    struct Case {
        std::int32_t speed_x;
        std::int32_t speed_y;
        std::int32_t target_x;
        std::int32_t target_y;
    };

    for (const Case& test : {Case{0x100000 - 0x100, 0x80000, 1000, 100}, Case{0x40000, 0x100000 - 0x100, 100, 250},
                             Case{-0x40000, -0x100000 + 0x100, 100, -150}}) {
        INFO("speed " << test.speed_x << ", " << test.speed_y);
        Sky sky;
        const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 0, 40), test.target_x);
        ProjectileBlock& block = sky.block(id);
        block.homing_started = 1;
        block.homing_speed_x = test.speed_x;
        block.homing_speed_y = test.speed_y;
        block.launch.target_y = px(test.target_y);
        sky.home(id);
        const std::int32_t x = sky.body(id).speed_x.raw();
        const std::int32_t y = sky.body(id).speed_y.raw();
        CHECK(std::max(x < 0 ? -x : x, y < 0 ? -y : y) == 0x100000);
        // The other axis keeps its sign.
        CHECK((x < 0) == (test.speed_x < 0));
        CHECK((y < 0) == (test.speed_y < 0));
    }
}

TEST_CASE("a map without width is the division WA.exe faults on", "[homing shot]") {
    Sky sky;
    sky.state.setup.map_width = 0;
    const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 0, 40), 400);
    sky.home(id);
    CHECK(sky.noted("a division WA.exe faults on (a homing shot's pull)"));
}

TEST_CASE("a shot of no homing kind only counts its homing time down", "[homing shot]") {
    Sky sky;
    const ObjectId id = sky.fire(homing(Homing::NONE, 0, 40), 400);
    sky.home(id);
    CHECK(sky.block(id).homing_started == 0);
    CHECK(sky.body(id).speed_x == Fixed());
    CHECK(sky.block(id).shot.bounce_explosion_variance == 20);
}

TEST_CASE("the pigeon turns away from landscape ahead, toward the side with room", "[homing shot]") {
    struct Case {
        std::int32_t speed_x;  // pixels a frame, right or left
        std::int32_t target_x;
        std::int32_t ground;  // 1 below, -1 above, 0 none near
        bool climbs;
    };

    for (const Case& test :
         {Case{8, 400, 1, true}, Case{8, 400, -1, false}, Case{-8, 400, -1, false}, Case{-8, 400, 1, true},
          Case{8, 400, 0, true}, Case{8, -300, 0, false}, Case{-8, 400, 0, true}}) {
        INFO("speed " << test.speed_x << " target " << test.target_x << " ground " << test.ground);
        Sky sky;
        // A wall 50 pixels ahead; ground 10 pixels below or above.
        const std::int32_t wall = test.speed_x > 0 ? 150 : 50;
        sky.solid(wall, 0, wall + 2, 256);

        if (test.ground != 0) {
            sky.solid(100, 100 + 10 * test.ground, 101, 101 + 10 * test.ground);
        }

        const ObjectId id = sky.fire(homing(Homing::AROUND_LAND, 0, 40), test.target_x, test.speed_x);
        sky.home(id);
        const std::int32_t x = sky.body(id).speed_x.raw();
        const std::int32_t y = sky.body(id).speed_y.raw();
        CHECK((y < 0) == test.climbs);
        // It flies on at 12 pixels a frame.
        const std::int64_t length_squared = (std::int64_t{x} * x) + (std::int64_t{y} * y);
        CHECK(length_squared > 0x8F00000000LL);
        CHECK(length_squared < 0x9100000000LL);
        CHECK(sky.block(id).homing_speed_x == x);
        CHECK(sky.block(id).homing_speed_y == y);
    }
}

TEST_CASE("with no landscape in sight the pigeon keeps its course and speed", "[homing shot]") {
    Sky sky;
    const ObjectId id = sky.fire(homing(Homing::AROUND_LAND, 0, 40), 1000, 8);
    sky.home(id);
    CHECK(sky.body(id).speed_y.raw() == 0);
    CHECK(sky.body(id).speed_x.raw() > px(8).raw());
    CHECK(sky.body(id).speed_x.raw() < px(10).raw());
}

TEST_CASE("a homing shot's frame homes unless it drowned in water it hits", "[homing shot]") {
    Sky sky;
    const ObjectId id = sky.fire(homing(Homing::STRAIGHT, 0, 40), 1000);
    sky.deliver(id, Message{.id = MessageId::FRAME});
    CHECK(sky.block(id).homing_started == 1);
    CHECK(sky.state.unported.parts.empty());
}
