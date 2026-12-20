// SPDX-License-Identifier: GPL-3.0-or-later
// The entity slots by kind (world/entities.hh): which body each kind of object
// runs, and the bookkeeping of the base constructor and destructor.
#include <match/attack_source.hh>
#include <objects/mine.hh>
#include <objects/strike_worm.hh>
#include <objects/timed_charge.hh>
#include <weapons/arrow.hh>
#include <weapons/projectile.hh>
#include <world/entities.hh>
#include <worms/worm.hh>

#include <wh/sim/state/crate.hh>
#include <wh/sim/state/dragon_ball.hh>
#include <wh/sim/state/fire.hh>
#include <wh/sim/state/gas_cloud.hh>
#include <wh/sim/state/oil_drum.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

std::int32_t respond(TestWorld& world, ObjectId receiver, ObjectId moving, HitSide direction) {
    std::int32_t result = -1;
    world.with_delivery(
        [&](MatchDelivery& delivery) { result = respond_to_hit(delivery, receiver, moving, direction); });
    return result;
}

}  // namespace

TEST_CASE("an object's entity part, or nothing for an object that is not an entity", "[entities]") {
    TestWorld world;
    CHECK(entity_of(world.state, world.landscape) == &world.state.objects.get<LandscapeEntity>(world.landscape).entity);
    CHECK(entity_of(world.state, world.teams[0]) == nullptr);
    CHECK(entity_of(world.state, ObjectId{999}) == nullptr);
    const MatchState& view = world.state;
    CHECK(entity_of(view, world.worm_id(1, 1)) == &world.worm(1, 1).entity);
    CHECK(entity_of(view, world.teams[0]) == nullptr);
}

TEST_CASE("only a worm is a worm, and a gravestone has no team", "[entities]") {
    TestWorld world({1, 1});
    const ObjectId stone = world.add_stone(5, 5);
    CHECK(is_worm(world.state, world.worm_id(2, 1)));
    CHECK_FALSE(is_worm(world.state, stone));
    CHECK_FALSE(is_worm(world.state, ObjectId{999}));
    CHECK(owner_team(world.state, world.worm_id(2, 1)) == 2);
    CHECK(owner_team(world.state, stone) == 0);
    CHECK(owner_team(world.state, ObjectId{999}) == 0);
    // A projectile's is the team that fired it.
    Projectile projectile{};
    projectile.block.launch.team = 2;
    const ObjectId shot = world.state.objects.add(world.root, projectile);
    CHECK_FALSE(is_worm(world.state, shot));
    CHECK(owner_team(world.state, shot) == 2);
    // A crate's is the team whose blast or push set it off.
    Crate crate{};
    const ObjectId box = world.state.objects.add(world.root, crate);
    CHECK(owner_team(world.state, box) == 0);
    world.state.objects.get<Crate>(box).block.blown_up_by = 2;
    CHECK(owner_team(world.state, box) == 2);
}

TEST_CASE("an attack source knows the team and worm of each kind of sender", "[entities]") {
    TestWorld world({1, 1});
    const auto add = [&](auto object) { return world.state.objects.add(world.root, object); };

    CHECK(attack_source_of(world.state, world.worm_id(2, 1)) == AttackSource{.team = 2, .worm = 1});
    CHECK(attack_source_of(world.state, ObjectId{999}) == AttackSource{});
    CHECK(attack_source_of(world.state, world.teams[0]) == AttackSource{});

    Projectile projectile{};
    projectile.block.launch.team = 2;
    projectile.block.launch.worm = 1;
    CHECK(attack_source_of(world.state, add(projectile)) == AttackSource{.team = 2, .worm = 1});

    Mine mine{};
    mine.block.launch.team = 2;
    mine.block.launch.worm = 1;
    CHECK(attack_source_of(world.state, add(mine)) == AttackSource{.team = 2, .worm = 1});

    Arrow arrow{};
    arrow.block.launch.team = 2;
    arrow.block.launch.worm = 1;
    CHECK(attack_source_of(world.state, add(arrow)) == AttackSource{.team = 2, .worm = 1});

    TimedCharge charge{};
    charge.block.launch.team = 2;
    charge.block.launch.worm = 1;
    CHECK(attack_source_of(world.state, add(charge)) == AttackSource{.team = 2, .worm = 1});

    DragonBall ball{};
    ball.block.launch.team = 2;
    ball.block.launch.worm = 1;
    CHECK(attack_source_of(world.state, add(ball)) == AttackSource{.team = 2, .worm = 1});

    StrikeWorm strike{};
    strike.block.team = 2;
    strike.block.slot = 1;
    CHECK(attack_source_of(world.state, add(strike)) == AttackSource{.team = 2, .worm = 1});

    Fire fire{};
    fire.block.launch.team = 2;
    CHECK(attack_source_of(world.state, add(fire)) == AttackSource{.team = 2});

    GasCloud cloud{};
    cloud.block.team = 2;
    CHECK(attack_source_of(world.state, add(cloud)) == AttackSource{.team = 2});

    OilDrum drum{};
    drum.block.set_off_by = 2;
    CHECK(attack_source_of(world.state, add(drum)) == AttackSource{.team = 2});

    Crate crate{};
    crate.block.blown_up_by = 2;
    CHECK(attack_source_of(world.state, add(crate)) == AttackSource{.team = 2});
}

TEST_CASE("a plain entity takes a hit; the landscape and what is not an entity do not", "[entities]") {
    TestWorld world;
    const ObjectId moving = world.add_stone(5, 5);
    const ObjectId hit = world.add_stone(6, 5);
    world.entity(moving).speed_x = Fixed::from_int(2);
    CHECK(respond(world, world.landscape, moving, HitSide::RIGHT) == 0);
    CHECK(respond(world, world.teams[0], moving, HitSide::RIGHT) == 0);
    CHECK(world.entity(moving).speed_x == Fixed::from_int(2));
    // The base entity's response: half the difference in momentum.
    CHECK(respond(world, hit, moving, HitSide::RIGHT) == 1);
    CHECK(world.entity(moving).speed_x == Fixed::from_int(1));
    CHECK(world.entity(hit).speed_x == Fixed::from_int(1));
}

TEST_CASE("a hit on something that is not an entity is confirmed and changes nothing", "[entities]") {
    TestWorld world;
    const ObjectId other = world.add_stone(6, 5);
    world.entity(other).speed_x = Fixed::from_int(3);
    bool counted = false;
    world.with_delivery(
        [&](MatchDelivery& delivery) { counted = confirm_hit(delivery, world.teams[0], other, HitSide::RIGHT); });
    CHECK(counted);
    CHECK(world.entity(other).speed_x == Fixed::from_int(3));
}

TEST_CASE("an arc that runs into something turns an entity's speed back", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    const ObjectId other = world.add_stone(6, 5);
    EntityBlock& entity = world.entity(stone);
    entity.restitution = Fixed::from_raw(0x8000);
    entity.speed_x = Fixed::from_int(2);
    entity.speed_y = Fixed::from_int(-4);
    EntityBlock& worm = world.worm(1, 1).entity.block;
    worm.restitution = Fixed::from_raw(0x8000);
    worm.speed_x = Fixed::from_int(-6);
    world.with_delivery([&](MatchDelivery& delivery) {
        arc_hit(delivery, stone, other);
        // A worm's arc does the same when what it hit is not a crate.
        arc_hit(delivery, world.worm_id(1, 1), other);
        arc_hit(delivery, world.teams[0], other);
    });
    CHECK(entity.speed_x == Fixed::from_int(-1));
    CHECK(entity.speed_y == Fixed::from_int(2));
    CHECK(worm.speed_x == Fixed::from_int(3));
}

TEST_CASE("a push adds to an entity's speed, and a pushed worm slides", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.with_delivery([&](MatchDelivery& delivery) {
        push(delivery, stone, Fixed::from_int(1), Fixed::from_int(-2));
        push(delivery, world.worm_id(1, 1), Fixed::from_int(3), Fixed::from_int(4));
        push(delivery, world.teams[0], Fixed::from_int(3), Fixed::from_int(4));
    });
    CHECK(world.entity(stone).speed_x == Fixed::from_int(1));
    CHECK(world.entity(stone).speed_y == Fixed::from_int(-2));
    const EntityBlock& worm = world.worm(1, 1).entity.block;
    CHECK(worm_state_of(worm) == WormState::SLIDING);
    CHECK(worm.speed_x == Fixed::from_int(3));
    CHECK(worm.speed_y == Fixed::from_int(4));
}

TEST_CASE("only a worm reacts to skimming off the water", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.with_delivery([&](MatchDelivery& delivery) { skimmed(delivery, stone); });
    CHECK(world.state.transient.replay_wanted == 0u);
    // A worm tumbles and asks for the instant replay.
    world.with_delivery([&](MatchDelivery& delivery) { skimmed(delivery, world.worm_id(1, 1)); });
    CHECK(state_of(world.worm(1, 1)) == WormState::TUMBLING_NEW);
    CHECK(world.state.transient.replay_wanted == 1u);
}

TEST_CASE("only a projectile notices it starts or stops floating", "[entities]") {
    TestWorld world;
    Projectile projectile{};
    projectile.block.skip_splash_camera = 1;
    const ObjectId shot = world.state.objects.add(world.root, projectile);
    const ObjectId stone = world.add_stone(5, 5);
    using Bytes = std::array<std::uint8_t, sizeof(EntityBlock)>;
    const auto before = std::bit_cast<Bytes>(world.entity(stone));
    world.with_delivery([&](MatchDelivery& delivery) {
        floating_changed(delivery, shot);
        floating_changed(delivery, stone);
    });
    // The camera follows the projectile again; the base only moves the
    // camera.
    CHECK(world.state.objects.get<Projectile>(shot).block.skip_splash_camera == 0);
    CHECK(std::bit_cast<Bytes>(world.entity(stone)) == before);
}

TEST_CASE("a gap in the arc takes an entity off its arc and knocks a worm on one", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    EntityBase& entity = *entity_of(world.state, stone);
    entity.block.projectile_physics = 1;
    entity.block.arc_steps = 1;
    entity.arc = {{1, 0}};
    EntityBase& worm = world.worm(1, 1).entity;
    worm.block.projectile_physics = 1;
    worm.arc = {{1, 0}};
    world.with_delivery([&](MatchDelivery& delivery) {
        arc_gap(delivery, stone);
        arc_gap(delivery, world.worm_id(1, 1));
        arc_gap(delivery, world.teams[0]);
    });
    CHECK(entity.arc.empty());
    CHECK(entity.block.projectile_physics == 0);
    CHECK(worm_state_of(worm.block) == WormState::KNOCKED);
    CHECK(worm.block.projectile_physics == 0);
    CHECK(worm.arc.empty());
}

TEST_CASE("only an entity takes an impulse", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.entity(stone).mass = Fixed::from_int(2);
    bool to_stone = false;
    bool to_team = true;
    world.with_delivery([&](MatchDelivery& delivery) {
        to_stone = impulse(delivery, stone, 0x40000, -0x20000, 7);
        to_team = impulse(delivery, world.teams[0], 0x40000, -0x20000, 7);
    });
    CHECK(to_stone);
    CHECK_FALSE(to_team);
    // Divided by the mass of 2.
    CHECK(world.entity(stone).speed_x == Fixed::from_int(2));
    CHECK(world.entity(stone).speed_y == Fixed::from_int(-1));
    CHECK(world.entity(stone).spin == 7);
}

TEST_CASE("a new entity's block is the base constructor's", "[entities]") {
    MatchState state{};
    state.settings.entity_friction = 0x1234;
    const EntityBlock block = new_entity_block(state, Layer::GRAVESTONES, 2);
    CHECK(block.layer == Layer::GRAVESTONES);
    CHECK(block.shape == 2u);
    CHECK(block.mass == Fixed::from_int(1));
    CHECK(block.friction == Fixed::from_raw(0x1234));
    CHECK(block.restitution == Fixed::from_raw(0x9999));
    // It waits above the map until it is placed.
    CHECK(block.y == Fixed::from_int(-1024));
    CHECK(block.x == Fixed());
    CHECK(block.targetable == 0u);
}

TEST_CASE("an entity joins the end of the world's list and of its layer's", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.state.objects.add(world.root, Gravestone{});
    const ObjectId outside = world.state.objects.add(world.root, Gravestone{});
    world.state.transient.collision_cache.entity = world.landscape;
    join_world(world.state, stone, Layer::GRAVESTONES);
    CHECK(world.state.transient.collision_cache.entity == NO_OBJECT);
    CHECK(world.state.world.entities.slots().back() == stone);
    CHECK(world.state.world.layers[13].slots().back() == stone);
    // Past the last layer, only the list of all entities.
    join_world(world.state, outside, static_cast<Layer>(32));
    CHECK(world.state.world.entities.slots().back() == outside);

    for (const SlotList& layer : world.state.world.layers) {
        CHECK_FALSE(layer.index_of(outside).has_value());
    }
}

TEST_CASE("a destroyed entity's own sound stops as it goes", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.events.events.clear();
    world.with_delivery([&](MatchDelivery& delivery) { destroy_entity(delivery, stone); });
    CHECK(world.state.objects.find(stone)->removed);
    CHECK(world.events.told<SoundStopped>() ==
          std::vector{SoundStopped{.slot = {.owner = stone, .field = ENTITY_SOUND_FIELD}}});
}

TEST_CASE("a destroyed entity leaves the world's lists and the tree", "[entities]") {
    TestWorld world;
    const ObjectId stone = world.add_stone(5, 5);
    world.state.transient.collision_cache.entity = stone;
    destroy_entity(world.state, stone);
    CHECK(world.state.transient.collision_cache.entity == NO_OBJECT);
    CHECK_FALSE(world.state.world.entities.index_of(stone).has_value());
    CHECK_FALSE(world.state.world.layers[13].index_of(stone).has_value());
    CHECK(world.state.objects.at(stone).removed);

    // One whose layer is past the last leaves the list of all entities only.
    const ObjectId outside = world.add_stone(6, 5);
    world.entity(outside).layer = static_cast<Layer>(40);
    destroy_entity(world.state, outside);
    CHECK_FALSE(world.state.world.entities.index_of(outside).has_value());
    CHECK(world.state.world.layers[13].index_of(outside).has_value());
    CHECK(world.state.objects.at(outside).removed);

    // An object that is not an entity only leaves the tree.
    const std::size_t entities = world.state.world.entities.size();
    destroy_entity(world.state, world.teams[0]);
    CHECK(world.state.objects.at(world.teams[0]).removed);
    CHECK(world.state.world.entities.size() == entities);
}
