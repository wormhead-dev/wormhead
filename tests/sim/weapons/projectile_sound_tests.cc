// SPDX-License-Identifier: GPL-3.0-or-later
// A projectile's sounds: its slots, the sound ids of a weapon's table, and
// the line a worm near a ticking fuse calls out.
#include <weapons/projectile_sound.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <utility>
#include <variant>

using namespace wh::sim;
using testing::TestWorld;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;

TEST_CASE("a table's sound id is a sample, looped by bit 16", "[projectile sound]") {
    const TableSound plain = table_sound(0x39);
    CHECK(plain.sound == wh::ids::Sound{EffectSample::SPLASH});
    CHECK_FALSE(plain.loop);
    const TableSound looped = table_sound(0x10020);
    CHECK(looped.sound == wh::ids::Sound{EffectSample::UNDER_WATER_LOOP});
    CHECK(looped.loop);
}

TEST_CASE("a projectile keeps its loops in its own slots", "[projectile sound]") {
    const ObjectId shot{7};
    CHECK(projectile_slot(shot, ProjectileSound::OWN) == SoundSlot{.owner = shot, .field = ENTITY_SOUND_FIELD});
    CHECK(projectile_slot(shot, ProjectileSound::FLIGHT) == SoundSlot{.owner = shot, .field = 1});
    CHECK(projectile_slot(shot, ProjectileSound::DIGGING) == SoundSlot{.owner = shot, .field = 2});
}

TEST_CASE("the nearest standing or moving worm calls out, the first of two as near", "[projectile sound]") {
    TestWorld world({1, 1});
    world.place_worm(1, 1, 20, 10);
    world.place_worm(2, 1, 10, 20);
    world.worm(2, 1).entity.block.layer = Layer::MOVING_WORMS;
    EntityBlock shot{};
    shot.x = Fixed::from_int(10);
    shot.y = Fixed::from_int(10);
    world.with_delivery(
        [&](MatchDelivery& delivery) { call_out_near_shot(delivery, shot, SpeechCategory::TAKE_COVER, 10); });
    auto queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{SpeechLine{.team = 1, .line = SpeechCategory::TAKE_COVER}});
    CHECK(queued[0].priority == 3);

    // A jumping worm is not asked; nor is anyone beyond reach.
    world.events.events.clear();
    world.worm(1, 1).entity.block.layer = Layer::JUMPING_WORMS;
    world.with_delivery(
        [&](MatchDelivery& delivery) { call_out_near_shot(delivery, shot, SpeechCategory::TAKE_COVER, 9); });
    CHECK(world.events.told<SoundQueued>().empty());
    world.with_delivery(
        [&](MatchDelivery& delivery) { call_out_near_shot(delivery, shot, SpeechCategory::TAKE_COVER, 10); });
    queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(std::get<SpeechLine>(queued[0].sound).team == 2);
}

TEST_CASE("an emptied slot in the world's list is passed over", "[projectile sound]") {
    TestWorld world({1, 1});
    world.place_worm(1, 1, 12, 10);
    world.place_worm(2, 1, 15, 10);
    REQUIRE(world.state.world.entities.empty_slot(world.worm_id(1, 1)));
    EntityBlock shot{};
    shot.x = Fixed::from_int(10);
    shot.y = Fixed::from_int(10);
    world.with_delivery(
        [&](MatchDelivery& delivery) { call_out_near_shot(delivery, shot, SpeechCategory::TAKE_COVER, 10); });
    const auto queued = world.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(std::get<SpeechLine>(queued[0].sound).team == 2);
}
