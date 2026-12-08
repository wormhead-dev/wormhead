// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/registry.hh>
#include <objects/gravestone.hh>
#include <world/explosions.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <support/event_log.hh>
#include <support/raw_payload.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>
#include <variant>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

// The manager and team 1, with a free entity handle, on a map with no
// landscape.
struct Fixture {
    MatchState state{};
    testing::EventLog events;
    ObjectId root;
    ObjectId team;

    Fixture() {
        state.settings.logic_version = 400;
        state.settings.entity_friction = 0x1234;
        state.data.frame.movement_speed = 1;
        state.data.frame.lowest_spawn_y = 1000;
        state.data.handles.capacity = HANDLE_SLOTS;
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slot_count = 1;
        state.data.random.secondary_random = 0x42;
        root = state.objects.add_root(Manager{});
        Team team_object{};
        team_object.keys = {.first = 1, .second = static_cast<std::uint8_t>(RegistryKind::TEAM)};
        team = state.objects.add(root, team_object);
    }

    ObjectId spawn(Fixed x, Fixed y) {
        ObjectId id = NO_OBJECT;
        MatchStage stage(state.objects, state);
        stage.call(root, [&](auto&, MatchDelivery& delivery) { id = spawn_gravestone(delivery, 1, x, y, -1); });
        return id;
    }

    Gravestone& stone(ObjectId id) { return state.objects.get<Gravestone>(id); }

    void deliver(ObjectId id, const Message& message) {
        MatchStage stage(state.objects, state, &events);
        stage.deliver(id, message);
    }
};

}  // namespace

TEST_CASE("a dead worm's gravestone joins its team and the world", "[gravestone]") {
    Fixture fixture;
    const ObjectId id = fixture.spawn(Fixed::from_int(50), Fixed::from_int(60));
    REQUIRE(id != NO_OBJECT);
    CHECK(fixture.state.objects.at(fixture.team).children.slots().back() == id);
    CHECK(fixture.state.world.entities.index_of(id) == 0u);
    CHECK(fixture.state.world.layers[13].index_of(id) == 0u);
    const Gravestone& stone = fixture.stone(id);
    CHECK(stone.keys == StreamKeys{});
    CHECK(stone.block.team == 1);
    CHECK(stone.block.spin == -1);
    CHECK(stone.block.spawn_x == Fixed::from_int(50));
    CHECK(stone.block.handle_slot == 9);
    CHECK(fixture.state.data.handles.free_slot_count == 0u);
    const EntityBlock& entity = stone.entity.block;
    // Nothing in the way, so it is where the worm was.
    CHECK(entity.x == Fixed::from_int(50));
    CHECK(entity.y == Fixed::from_int(60));
    CHECK(entity.layer == Layer::GRAVESTONES);
    CHECK(entity.shape == 2u);
    CHECK(entity.collides_with == 0x00400002u);
    CHECK(entity.impulse_scale == Fixed::from_raw(0x8000));
    CHECK(entity.speed_y == Fixed::from_int(-2));
    CHECK(entity.bounce_x == Fixed::from_raw(0x9999));
    CHECK(entity.friction == Fixed::from_raw(0x1234));
    CHECK(entity.targetable == 1u);
}

TEST_CASE("a gravestone without its team is not made", "[gravestone]") {
    Fixture fixture;
    fixture.state.objects.remove(fixture.team);
    CHECK(fixture.spawn(Fixed::from_int(50), Fixed::from_int(60)) == NO_OBJECT);
    REQUIRE(fixture.state.unported.parts.size() == 1);
    CHECK(std::string(fixture.state.unported.parts[0]) == "a gravestone without its team");
}

TEST_CASE("a gravestone spins, sinks with bubbles and goes below the map", "[gravestone]") {
    Fixture fixture;
    const ObjectId id = fixture.spawn(Fixed::from_int(50), Fixed::from_int(60));
    Gravestone& stone = fixture.stone(id);
    stone.entity.block.speed_y = Fixed();
    fixture.deliver(id, Message{.id = MessageId::FRAME});
    CHECK(stone.block.sprite_spin == 1310u);
    CHECK(fixture.state.data.frame.physics_countdown == 0);

    // Under water it collides with the water only, and every fourth frame a
    // bubble draws its look.
    stone.entity.block.drowned = 1;
    stone.entity.block.speed_y = Fixed::from_int(1);

    for (int frame = 0; frame < 4; ++frame) {
        fixture.deliver(id, Message{.id = MessageId::FRAME});
    }

    CHECK(stone.block.has_drowned == 1u);
    CHECK(stone.entity.block.collides_with == 0x00400000u);
    CHECK(stone.block.bubble_phase == 0u);
    CHECK(fixture.state.data.random.secondary_random == wh::math::Lcg(0x42).next());
    CHECK(fixture.events.told<BubbleReleased>() == std::vector{BubbleReleased{.x = stone.entity.block.x,
                                                                              .y = stone.entity.block.y,
                                                                              .sizing = BubbleSizing::LOW_QUARTER,
                                                                              .water_line = 0,
                                                                              .secondary_random = 0x42}});
    // While it moves it holds the physics.
    CHECK(fixture.state.data.frame.physics_countdown == 12);

    stone.entity.block.y = Fixed::from_int(1000);
    fixture.deliver(id, Message{.id = MessageId::FRAME});
    CHECK(fixture.state.objects.at(id).removed);
    CHECK(fixture.state.world.entities[0] == NO_OBJECT);
}

TEST_CASE("explosions push a gravestone up, not sideways, until it sinks", "[gravestone]") {
    Fixture fixture;
    const ObjectId id = fixture.spawn(Fixed::from_int(50), Fixed::from_int(60));
    Gravestone& stone = fixture.stone(id);
    stone.entity.block.speed_y = Fixed();
    const Payload blast = payload_of({1, Fixed::from_int(45).raw(), Fixed::from_int(70).raw(), 100, 30, 0, 0});
    const Message explosion{.id = MessageId::EXPLOSION, .payload = blast, .size = PAYLOAD_SIZE};
    fixture.deliver(id, explosion);
    CHECK(stone.entity.block.speed_x == Fixed());
    CHECK(stone.entity.block.speed_y.raw() < 0);
    CHECK(stone.entity.block.impulse_total == 0);

    const Payload push = payload_of({0, 0, 0, 0x10000, 0x20000});
    stone.entity.block.speed_y = Fixed();
    fixture.deliver(id, Message{.id = MessageId::PUSH, .payload = push, .size = PAYLOAD_SIZE});
    CHECK(stone.entity.block.speed_x == Fixed());
    CHECK(stone.entity.block.speed_y == Fixed::from_int(2));

    // The push's damage is cleared in the sender's buffer, for the objects
    // after it; a payload too short to hold it is pushed as it is.
    Payload shared = payload_of({0, 0, 0, 0x10000, 0x20000, 25, 1});
    fixture.deliver(id, Message{.id = MessageId::PUSH, .payload = shared, .size = PAYLOAD_SIZE, .shared = shared});
    CHECK(shared[5] == 0);
    CHECK(shared[6] == 1);
    const std::array<std::int32_t, 5> short_push{0, 0, 0, 0x10000, 0x20000};
    stone.entity.block.speed_y = Fixed();
    fixture.deliver(id, Message{.id = MessageId::PUSH, .payload = short_push, .size = 20});
    CHECK(stone.entity.block.speed_y == Fixed::from_int(2));

    stone.block.has_drowned = 1;
    stone.entity.block.speed_y = Fixed();
    fixture.deliver(id, explosion);
    fixture.deliver(id, Message{.id = MessageId::PUSH, .payload = push, .size = PAYLOAD_SIZE});
    CHECK(stone.entity.block.speed_y == Fixed());
    // Drawing is not its business here; other messages go to the base.
    fixture.deliver(id, Message{.id = MessageId::RENDER});
    fixture.deliver(id, Message{.id = MessageId::SET_WIND_TARGET});
}
