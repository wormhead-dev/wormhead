// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape entity's handler: the background's wind, and the craters
// and effects of explosions.
#include <world/explosions.hh>

#include <wh/math/random.hh>

#include <support/raw_payload.hh>
#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>
#include <variant>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

constexpr std::int32_t SIZE = 64;

// A match whose landscape is solid, 64 pixels square, and all cuttable.
struct Fixture : TestMatch {
    Fixture() : TestMatch({1}) {
        CollisionMask& mask = state.landscape.mask;
        mask.width = SIZE;
        mask.height = SIZE;
        mask.stride = SIZE / 8;
        mask.rows.assign(mask.stride * SIZE, 0xFF);
        state.landscape.clip_right = SIZE;
        state.landscape.clip_bottom = SIZE;
        state.data.random.secondary_random = 0x1234;
    }

    LandscapeEntity& land() { return state.objects.get<LandscapeEntity>(landscape); }

    [[nodiscard]] bool solid_at(std::int32_t x, std::int32_t y) const {
        const CollisionMask& mask = state.landscape.mask;
        const std::size_t at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
        return ((mask.rows[at] >> (x % 8)) & 1) != 0;
    }

    void blast(MessageId id, std::int32_t kind, Fixed x, Fixed y, std::int32_t strength) {
        const Payload payload = payload_of({kind, x.raw(), y.raw(), 100, strength, 0, 0});
        deliver(landscape, Message{.id = id, .payload = payload, .size = PAYLOAD_SIZE});
    }
};

// The secondary generator `draws` steps on from the fixture's seed.
std::uint32_t after_draws(int draws) {
    wh::math::Lcg random(0x1234);

    for (int draw = 0; draw < draws; ++draw) {
        random.next();
    }

    return random.state();
}

}  // namespace

TEST_CASE("the landscape takes the wind's target and eases its wind toward it each frame", "[landscape entity]") {
    Fixture fixture;
    const Payload wind = payload_of({1000});
    fixture.deliver(fixture.landscape, Message{.id = MessageId::SET_WIND_TARGET, .payload = wind, .size = 4});
    CHECK(fixture.land().block.target_wind == Fixed::from_raw(1000));

    for (const std::int32_t expected : {327, 654, 981, 1000}) {
        fixture.deliver(fixture.landscape, Message{.id = MessageId::FRAME});
        CHECK(fixture.land().block.wind == Fixed::from_raw(expected));
    }
}

TEST_CASE("an explosion draws its sound, cuts its crater and throws debris and rings", "[landscape entity]") {
    Fixture fixture;
    fixture.blast(MessageId::EXPLOSION, 1, Fixed::from_int(20), Fixed::from_int(20), 30);
    // A disc of 31 around (20, 20).
    CHECK_FALSE(fixture.solid_at(20, 20));
    CHECK_FALSE(fixture.solid_at(50, 20));
    CHECK(fixture.solid_at(51, 20));
    // One draw picks the sound, five pieces of debris draw four each, and
    // two rings of 30 / 10 + 3 puffs one each.
    CHECK(fixture.state.data.random.secondary_random == after_draws(1 + 5 * 4 + 2 * 6));
}

TEST_CASE("a projectile's warning cuts and throws as an explosion does", "[landscape entity]") {
    Fixture fixture;
    fixture.blast(MessageId::EXPLOSION_WARNING, 1, Fixed::from_int(20), Fixed::from_int(20), 30);
    CHECK_FALSE(fixture.solid_at(50, 20));
    CHECK(fixture.solid_at(51, 20));
    CHECK(fixture.state.data.random.secondary_random == after_draws(1 + 5 * 4 + 2 * 6));
}

TEST_CASE("explosions of kinds 3 to 5 draw for their sound, other kinds do not", "[landscape entity]") {
    // Without strength: no debris, and two rings of three puffs.
    for (const std::int32_t kind : {3, 4, 5}) {
        INFO("kind " << kind);
        Fixture fixture;
        fixture.blast(MessageId::EXPLOSION, kind, Fixed::from_int(20), Fixed::from_int(20), 0);
        CHECK(fixture.state.data.random.secondary_random == after_draws(1 + 6));
    }

    for (const std::int32_t kind : {0, 2, 6}) {
        INFO("kind " << kind);
        Fixture fixture;
        fixture.blast(MessageId::EXPLOSION, kind, Fixed::from_int(20), Fixed::from_int(20), 0);
        CHECK(fixture.state.data.random.secondary_random == after_draws(6));
    }
}

TEST_CASE("the crater is centred on the blast's whole pixel and grows with the movement speed", "[landscape entity]") {
    // Strength 10 at speed 1: a radius of 10, the stencil disc of 12.
    Fixture normal;
    normal.blast(MessageId::EXPLOSION, 2, Fixed::from_int(20) + Fixed::from_raw(0xFFFF), Fixed::from_int(20), 10);
    CHECK_FALSE(normal.solid_at(31, 20));
    CHECK(normal.solid_at(32, 20));
    CHECK_FALSE(normal.solid_at(9, 20));
    CHECK(normal.solid_at(8, 20));
    // At speed 2 a radius of 20, the disc of 24.
    Fixture fast;
    fast.state.data.frame.movement_speed = 2;
    fast.blast(MessageId::EXPLOSION, 2, Fixed::from_int(20), Fixed::from_int(20), 10);
    CHECK_FALSE(fast.solid_at(43, 20));
    CHECK(fast.solid_at(44, 20));
}

TEST_CASE("drawing and the presentation tick leave the landscape alone; the rest reach the base entity",
          "[landscape entity]") {
    Fixture fixture;
    EntityBlock& entity = fixture.land().entity.block;
    entity.mass = Fixed::from_int(1);
    const Payload push = payload_of({0, 0, 0, 0x30000, -0x10000});

    for (const MessageId id : {MessageId::RENDER, MessageId::PRESENTATION}) {
        fixture.deliver(fixture.landscape, Message{.id = id, .payload = push, .size = PAYLOAD_SIZE});
        CHECK(entity.speed_x == Fixed());
        CHECK(entity.speed_y == Fixed());
    }

    // Message PUSH: the base entity's push by the payload's own amounts.
    fixture.deliver(fixture.landscape, Message{.id = MessageId::PUSH, .payload = push, .size = PAYLOAD_SIZE});
    CHECK(entity.speed_x == Fixed::from_int(3));
    CHECK(entity.speed_y == Fixed::from_int(-1));
}

TEST_CASE("an explosion's sound is heard from the blast: one of three, or a ricochet one time in sixteen",
          "[landscape entity]") {
    // A secondary generator state whose next draw `wanted` accepts.
    const auto seed_drawing = [](auto wanted) {
        for (std::uint32_t seed = 0;; ++seed) {
            wh::math::Lcg random(seed);
            if (wanted(random.next())) {
                return seed;
            }
        }
    };

    for (std::uint32_t pick = 0; pick < 3; ++pick) {
        Fixture fixture;
        fixture.state.data.random.secondary_random =
            seed_drawing([pick](std::uint32_t drawn) { return (drawn & 0xFFU) % 3 == pick; });
        fixture.blast(MessageId::EXPLOSION, 1, Fixed::from_int(20), Fixed::from_int(30), 0);
        const auto queued = fixture.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == wh::ids::Sound{static_cast<wh::ids::EffectSample>(
                                     std::to_underlying(wh::ids::EffectSample::EXPLOSION1) + pick)});
        CHECK(queued[0].priority == 7);
        CHECK(
            queued[0].source ==
            SoundSource{.from = Heard::POINT, .x = Fixed::from_int(20), .y = Fixed::from_int(30), .object = NO_OBJECT});
    }

    for (const bool ricochet : {false, true}) {
        Fixture fixture;
        fixture.state.data.random.secondary_random =
            seed_drawing([ricochet](std::uint32_t drawn) { return ((drawn & 0xFU) == 0) == ricochet; });
        fixture.blast(MessageId::EXPLOSION, 4, Fixed::from_int(20), Fixed::from_int(30), 0);
        const auto queued = fixture.events.told<SoundQueued>();
        REQUIRE(queued.size() == (ricochet ? 1U : 0U));

        if (ricochet) {
            CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::RICOCHET});
            CHECK(queued[0].priority == 6);
        }
    }
}
