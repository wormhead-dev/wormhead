// SPDX-License-Identifier: GPL-3.0-or-later
// The sounds every entity asks for: its own sound slot, a sound queued
// where it is, and the water's splashes.
#include <world/entities.hh>
#include <world/entity_sound.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::ids::EffectSample;
using wh::math::Fixed;

TEST_CASE("an entity's own sound is restarted, let go and stopped in its slot", "[entity sound]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 6);
    world.with_delivery([&](MatchDelivery& delivery) {
        delivery.call(stone, [&](auto&, MatchDelivery& own) {
            restart_own_sound(own, world.entity(stone), EffectSample::CRATE_IMPACT, 0x4000);
            release_own_sound(own);
            stop_own_sound(own);
        });
    });
    const SoundSlot own{.owner = stone, .field = ENTITY_SOUND_FIELD};
    const auto started = world.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == wh::ids::Sound{EffectSample::CRATE_IMPACT});
    CHECK(started[0].priority == 0);
    CHECK(started[0].volume.raw() == 0x4000);
    CHECK_FALSE(started[0].boing);
    CHECK(started[0].slot == own);
    CHECK(started[0].source ==
          SoundSource{.from = Heard::OBJECT, .x = Fixed::from_int(5), .y = Fixed::from_int(6), .object = stone});
    CHECK(world.events.told<SoundSlotReleased>() == std::vector{SoundSlotReleased{.slot = own}});
    CHECK(world.events.told<SoundStopped>() == std::vector{SoundStopped{.slot = own}});
}

TEST_CASE("an entity entering the water splashes by its speed; skimming splishes", "[entity sound]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.entity(stone).speed_x = Fixed::from_raw(-0x30000);
    world.entity(stone).speed_y = Fixed::from_raw(0x20000);
    world.with_delivery([&](MatchDelivery& delivery) {
        floating_changed(delivery, stone);
        skimmed(delivery, stone);
        floating_changed(delivery, world.teams[0]);  // not an entity: no splash
    });
    const auto queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 2);
    CHECK(queued[0].sound == wh::ids::Sound{EffectSample::SPLASH});
    CHECK(queued[0].priority == 0);
    CHECK(queued[0].volume.raw() == 0x50000 / 5 + 0x8000);
    CHECK(queued[0].pitch.raw() == 0x10000);
    CHECK(queued[0].source.object == stone);
    CHECK(queued[1].sound == wh::ids::Sound{EffectSample::SPLISH});
    CHECK(queued[1].volume.raw() == 0x10000);
}

TEST_CASE("a projectile splashes unless its last change asked for none", "[entity sound]") {
    TestWorld world;
    Projectile projectile{};
    projectile.block.skip_splash_camera = 1;
    const ObjectId shot = world.state.objects.add(world.root, projectile);
    world.with_delivery([&](MatchDelivery& delivery) {
        floating_changed(delivery, shot);
        floating_changed(delivery, shot);
    });
    CHECK(world.events.told<SoundQueued>().size() == 1);
}

TEST_CASE("a worm skimming off the water splishes before it tumbles", "[entity sound]") {
    TestWorld world;
    world.with_delivery([&](MatchDelivery& delivery) { skimmed(delivery, world.worm_id(1, 1)); });
    const auto queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{EffectSample::SPLISH});
}

TEST_CASE("a gravestone knocks a fifth as loud as its speed, unless an earthquake shakes the map", "[entity sound]") {
    for (const std::int32_t shake : {0, 8}) {
        TestWorld world;
        world.state.data.random.quake_shake = shake;
        const ObjectId stone = world.add_stone(5, 5);
        world.entity(stone).speed_x = Fixed::from_raw(-0x30000);
        world.entity(stone).speed_y = Fixed::from_raw(0x20000);
        world.with_delivery(
            [&](MatchDelivery& delivery) { confirm_hit(delivery, stone, world.landscape, HitSide::DOWN); });
        const auto started = world.events.told<SoundStarted>();

        if (shake != 0) {
            CHECK(started.empty());
            continue;
        }

        REQUIRE(started.size() == 1);
        CHECK(started[0].sound == wh::ids::Sound{EffectSample::CROSS_IMPACT});
        CHECK(started[0].volume.raw() == 0x50000 / 5);
        CHECK(started[0].slot == SoundSlot{.owner = stone, .field = ENTITY_SOUND_FIELD});
    }
}
