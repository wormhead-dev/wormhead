// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/registry.hh>
#include <world/explosions.hh>

#include <support/raw_payload.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <variant>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

// The manager (registry keys 0, 20), a gravestone in the world with a decor
// sprite of its own to see what it passes on.
struct Fixture {
    MatchState state{};
    ObjectId root;
    ObjectId stone;
    ObjectId child;

    Fixture() {
        state.settings.logic_version = 400;
        state.data.frame.movement_speed = 1;
        Manager manager{};
        manager.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::MANAGER)};
        root = state.objects.add_root(manager);
        Gravestone gravestone{};
        gravestone.entity.block.mass = Fixed::from_int(1);
        gravestone.entity.block.impulse_scale = Fixed::from_int(1);
        gravestone.entity.block.x = Fixed::from_int(100);
        gravestone.entity.block.y = Fixed::from_int(100);
        stone = state.objects.add(root, gravestone);
        child = state.objects.add(stone, Decor{});
        state.world.entities.append(stone);
    }

    EntityBlock& entity() { return state.objects.get<Gravestone>(stone).entity.block; }

    Manager& manager() { return state.objects.get<Manager>(root); }

    // The base entity's handler on the gravestone.
    void receive_base(const Message& message) {
        MatchStage stage(state.objects, state);
        stage.call(stone, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::same_as<std::remove_cvref_t<decltype(object)>, Gravestone>) {
                receive_as_entity(object.entity, message, delivery);
            }
        });
    }

    std::int32_t push(std::int32_t push_percent, std::int32_t strength, Fixed x, Fixed y) {
        std::int32_t hit = 0;
        MatchStage stage(state.objects, state);
        stage.call(stone, [&](auto& object, MatchDelivery& delivery) {
            if constexpr (std::same_as<std::remove_cvref_t<decltype(object)>, Gravestone>) {
                hit = blast_push(delivery, object.entity,
                                 Explosion{.x = x, .y = y, .push_percent = push_percent, .strength = strength});
            }
        });
        return hit;
    }
};

Message explosion(const Payload& payload) {
    return Message{.id = MessageId::EXPLOSION, .payload = payload, .size = PAYLOAD_SIZE};
}

}  // namespace

TEST_CASE("an explosion pushes an entity away by how near it is", "[explosions]") {
    Fixture fixture;
    // Ten pixels below it, strength 30: within 64 pixels, 0.84375 of the way
    // in, a hit of 25, pushed straight up by a fifth of it.
    CHECK(fixture.push(100, 30, Fixed::from_int(100), Fixed::from_int(110)) == 25);
    CHECK(fixture.entity().speed_x == Fixed());
    CHECK(fixture.entity().speed_y == Fixed::from_raw(-25 * 0x10000 / 5));
    // The percentage and the impulse scale scale the push.
    fixture.entity().speed_y = Fixed();
    fixture.entity().impulse_scale = Fixed::from_raw(0x8000);
    CHECK(fixture.push(50, 30, Fixed::from_int(100), Fixed::from_int(110)) == 25);
    CHECK(fixture.entity().speed_y == Fixed::from_raw(-25 * 0x10000 / 5 / 2 / 2));
}

TEST_CASE("an explosion out of reach, or of no strength, pushes nothing", "[explosions]") {
    Fixture fixture;
    CHECK(fixture.push(100, 30, Fixed::from_int(100), Fixed::from_int(200)) == 0);
    // (strength * speed + 2) << 17 is 0: no reach at all.
    CHECK(fixture.push(100, -2, Fixed::from_int(100), Fixed::from_int(101)) == 0);
    // In reach but no strength: a hit of 0.
    CHECK(fixture.push(100, 0, Fixed::from_int(100), Fixed::from_int(101)) == 0);
    CHECK(fixture.entity().speed_y == Fixed());
}

TEST_CASE("the base entity counts the hit and may report it to the manager", "[explosions]") {
    Fixture fixture;
    fixture.entity().settle_hold = -5;
    // Before logic version 78 the manager notes a hit of 80 or more percent.
    fixture.state.settings.logic_version = 77;
    fixture.manager().turn.last_team = 2;
    const Payload payload = payload_of({1, Fixed::from_int(100).raw(), Fixed::from_int(110).raw(), 100, 30, 1, 0});
    fixture.receive_base(explosion(payload));
    CHECK(fixture.entity().settle_hold == 0);
    CHECK(fixture.entity().impulse_total == 25);
    // 25 * 100 / 30 = 83 percent.
    CHECK(fixture.manager().turn.status_teams[1] == 2u);
}

TEST_CASE("a hit report of an explosion without strength is the fault WA.exe would stop on", "[explosions]") {
    Fixture fixture;
    const Payload payload = payload_of({1, Fixed::from_int(100).raw(), Fixed::from_int(101).raw(), 100, 0, 1, 0});
    fixture.receive_base(explosion(payload));
    REQUIRE(fixture.state.unported.parts.size() == 1);
    CHECK(std::string(fixture.state.unported.parts[0]) == "a division WA.exe faults on (an explosion's hit report)");
}

TEST_CASE("message PUSH pushes by its own amounts, the frame stops, the rest goes on", "[explosions]") {
    Fixture fixture;
    fixture.entity().settle_hold = -1;
    const Payload push = payload_of({0, 0, 0, 0x30000, -0x40000});
    fixture.receive_base(Message{.id = MessageId::PUSH, .payload = push, .size = PAYLOAD_SIZE});
    CHECK(fixture.entity().settle_hold == 0);
    CHECK(fixture.entity().speed_x == Fixed::from_int(3));
    CHECK(fixture.entity().speed_y == Fixed::from_int(-4));

    Decor& decor = fixture.state.objects.get<Decor>(fixture.child);
    decor.block.frame_step = 1;
    fixture.receive_base(Message{.id = MessageId::FRAME});
    CHECK(decor.block.frame == 0);
    const Payload wind = payload_of({0x20000});
    fixture.receive_base(Message{.id = MessageId::SET_WIND_TARGET, .payload = wind, .size = 4});
    CHECK(decor.block.target_wind == Fixed::from_int(2));
}

TEST_CASE("an explosion is message EXPLOSION to the manager", "[explosions]") {
    Fixture fixture;
    fixture.manager().turn.active_worm_x = Fixed();
    MatchStage stage(fixture.state.objects, fixture.state);
    stage.call(fixture.stone, [&](auto&, MatchDelivery& delivery) {
        explode(delivery, Fixed::from_int(7), Fixed::from_int(8), 100, 30, 0, 1);
    });
    // The manager keeps where it was; the gravestone in reach took the push.
    CHECK(fixture.manager().turn.active_worm_x == Fixed::from_int(7));
    CHECK(fixture.manager().turn.active_worm_y == Fixed::from_int(8));
}
