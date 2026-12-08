// SPDX-License-Identifier: GPL-3.0-or-later
// Oil drums: the constructor's placement, the frame's sinking and going
// off, and the explosions and strikes that set one off.
#include <objects/oil_drum.hh>
#include <world/entities.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr std::uint32_t DRUM_SHAPE = 9;

// Teams 1 and 2 on the 64 pixel square test map, two entity handles free
// and the drum's shape one pixel.
struct Depot : TestWorld {
    Depot() : TestWorld({1, 1}) {
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slot_count = 2;
        state.setup.shapes[DRUM_SHAPE] = testing::solid_shape(1, 1);
        state.settings.logic_version = 500;
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::FIRES)};
        fires = state.objects.add(root, listener);
        state.settings.max_fires = 4;
    }

    ObjectId fires = NO_OBJECT;

    ObjectId put(std::int32_t x, std::int32_t y, bool settle = false) {
        return construct_oil_drum(state, root, Fixed::from_int(x), Fixed::from_int(y), settle);
    }

    OilDrum& drum(ObjectId id) { return state.objects.get<OilDrum>(id); }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

Payload blast_below(std::int32_t reports, std::int32_t team) {
    return payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, reports, team});
}

Payload strike(PushKind kind, std::int32_t damage, std::int32_t team) {
    return encode(Push{.kind = kind, .x = {}, .y = {}, .dx = 0, .dy = 0, .damage = damage, .team = team});
}

}  // namespace

TEST_CASE("an oil drum joins the world under its owner", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    CHECK(depot.state.objects.at(depot.root).children.slots().back() == id);
    CHECK(depot.state.world.layers[std::to_underlying(Layer::OIL_DRUMS)].index_of(id) == 0u);
    const OilDrum& drum = depot.drum(id);
    CHECK(drum.block.handle_slot == 10);
    CHECK(drum.block.push_damage_limit == 50);
    CHECK(drum.block.sunk == 0);
    const EntityBlock& entity = drum.entity.block;
    CHECK(entity.layer == Layer::OIL_DRUMS);
    CHECK(entity.shape == DRUM_SHAPE);
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(10));
    CHECK(entity.collides_with == 0x40180Eu);
    CHECK(entity.bounce_x == Fixed());
    CHECK(entity.bounce_y == Fixed::from_raw(0x8000));
    CHECK(entity.wind_scale == Fixed());
    CHECK(entity.mass == Fixed::from_int(1));
    CHECK(entity.targetable == 1u);
}

TEST_CASE("the control rules add the swinging and floating worms to what a drum collides with", "[oil_drum]") {
    for (const auto& [rules, layers] : {std::pair{std::uint8_t{2}, 0x40182Eu}, std::pair{std::uint8_t{8}, 0x40183Eu}}) {
        Depot depot;
        depot.state.setup.control_rules = rules;
        CHECK(depot.drum(depot.put(20, 10)).entity.block.collides_with == layers);
    }
}

TEST_CASE("a settled drum drops to the ground below or to the water", "[oil_drum]") {
    Depot depot;
    depot.solid(10, 30, 30, 64);
    const ObjectId grounded = depot.put(20, 5, true);
    CHECK(depot.drum(grounded).entity.block.y == Fixed::from_int(29));
    CHECK(depot.drum(grounded).entity.block.resting == 0);
    depot.state.data.frame.water_level = 20;
    const ObjectId floating = depot.put(40, 5, true);
    CHECK(depot.drum(floating).entity.block.y == Fixed::from_int(19));
}

TEST_CASE("a moving drum keeps the physics running; one under water sinks and bubbles", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    depot.frame(id);
    CHECK(depot.state.data.frame.physics_countdown == 0);
    depot.drum(id).entity.block.speed_x = Fixed::from_raw(1);
    depot.frame(id);
    CHECK(depot.state.data.frame.physics_countdown == 12);
    depot.drum(id).entity.block.drowned = 1;
    depot.drum(id).block.bubble_phase = 0xC000;
    const std::uint32_t secondary = depot.state.data.random.secondary_random;
    depot.frame(id);
    CHECK(depot.drum(id).block.sunk == 1);
    CHECK(depot.drum(id).block.bubble_phase == 0u);
    wh::math::Lcg bubble(secondary);
    bubble.next();
    CHECK(depot.state.data.random.secondary_random == bubble.state());
    CHECK(depot.events.told<BubbleReleased>() ==
          std::vector{BubbleReleased{.x = depot.drum(id).entity.block.x,
                                     .y = depot.drum(id).entity.block.y,
                                     .sizing = BubbleSizing::HIGH_QUARTER,
                                     .water_line = depot.state.data.frame.water_level,
                                     .secondary_random = secondary}});
    CHECK_FALSE(depot.gone(id));
}

TEST_CASE("a drum below the map's bottom is gone without exploding", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    depot.drum(id).entity.block.y = Fixed::from_int(1000);
    depot.drum(id).entity.block.state = 1;
    depot.frame(id);
    CHECK(depot.gone(id));
    CHECK(depot.state.objects.at(depot.fires).children.slots().empty());
}

TEST_CASE("a drum set off explodes at its next frame into four fires", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    depot.drum(id).entity.block.state = 1;
    depot.drum(id).block.set_off_by = 2;
    depot.frame(id);
    CHECK(depot.gone(id));
    const auto lit = depot.state.objects.at(depot.fires).children.slots();
    REQUIRE(lit.size() == 4);

    for (const ObjectId fire : lit) {
        const FireLaunch& launch = depot.state.objects.get<Fire>(fire).block.launch;
        CHECK(launch.x == Fixed::from_int(20));
        CHECK(launch.y == Fixed::from_int(10));
        CHECK(launch.lifetime_ms == 5000);
        CHECK(launch.generations == 15);
        CHECK(launch.team == 2);
    }

    CHECK(depot.state.data.handles.free_slot_count == 2u);
}

TEST_CASE("an explosion that pushes a drum sets it off for the explosion's team", "[oil_drum]") {
    struct Case {
        std::int32_t version;
        std::uint8_t friendly;
        std::uint8_t enemy;
        std::int32_t team;
    };

    // Before logic version 486 a match of full phasing forgets the team.
    for (const Case& test : {Case{500, 3, 3, 2}, Case{485, 3, 3, 0}, Case{485, 3, 0, 2}, Case{485, 0, 3, 2}}) {
        INFO("version " << test.version);
        Depot depot;
        depot.state.settings.logic_version = test.version;
        depot.state.settings.friendly_phasing = static_cast<Phasing>(test.friendly);
        depot.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy);
        const ObjectId id = depot.put(20, 20);
        depot.send(id, MessageId::EXPLOSION, blast_below(0, 2));
        CHECK(depot.drum(id).entity.block.state == 1);
        CHECK(depot.drum(id).entity.block.impulse_total == 0);
        CHECK(depot.drum(id).block.set_off_by == test.team);
    }
}

TEST_CASE("an explosion out of reach, or one reaching a sunk drum, leaves it alone", "[oil_drum]") {
    Depot depot;
    const ObjectId far = depot.put(300, 300);
    depot.send(far, MessageId::EXPLOSION, blast_below(0, 2));
    CHECK(depot.drum(far).entity.block.state == 0);
    const ObjectId sunk = depot.put(20, 20);
    depot.drum(sunk).block.sunk = 1;
    depot.send(sunk, MessageId::EXPLOSION, blast_below(0, 2));
    CHECK(depot.drum(sunk).entity.block.state == 0);
    CHECK(depot.drum(sunk).entity.block.speed_y == Fixed());
}

TEST_CASE("a drum never reports an explosion; before logic version 78 it clears the sender's word 5", "[oil_drum]") {
    for (const auto& [version, cleared] : {std::pair{77, true}, std::pair{78, false}}) {
        Depot depot;
        depot.state.settings.logic_version = version;
        Payload words = blast_below(1, 0);
        depot.deliver(depot.put(20, 20),
                      Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
        CHECK(words[5] == (cleared ? 0 : 1));
        CHECK(depot.state.unported.parts.empty());
    }
}

TEST_CASE("fire's strikes add up to 50 damage; any other strike sets a drum off", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 20);
    depot.send(id, MessageId::PUSH, strike(PushKind::FIRE, 30, 1));
    CHECK(depot.drum(id).block.push_damage == 30);
    CHECK(depot.drum(id).entity.block.state == 0);
    depot.send(id, MessageId::PUSH, strike(PushKind::FIRE, 20, 2));
    CHECK(depot.drum(id).entity.block.state == 1);
    CHECK(depot.drum(id).block.set_off_by == 2);

    const ObjectId other = depot.put(30, 20);
    depot.send(other, MessageId::PUSH, strike(PushKind::GUNFIRE, 0, 1));
    CHECK(depot.drum(other).entity.block.state == 1);
    CHECK(depot.drum(other).block.set_off_by == 1);
}

TEST_CASE("a sunk drum ignores strikes, and other messages reach it as any entity", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 20);
    depot.drum(id).block.sunk = 1;
    depot.send(id, MessageId::PUSH, strike(PushKind::GUNFIRE, 0, 1));
    CHECK(depot.drum(id).entity.block.state == 0);
    depot.deliver(id, Message{.id = MessageId::RENDER});
    depot.deliver(id, Message{.id = MessageId::ANNOUNCE});
    CHECK_FALSE(depot.gone(id));
}

TEST_CASE("a drum's slots: no give when hit, and the team that set it off", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 20);
    const ObjectId other = depot.put(21, 20);
    depot.drum(id).block.set_off_by = 2;
    std::int32_t given = -1;
    depot.with_delivery([&](MatchDelivery& delivery) { given = respond_to_hit(delivery, id, other, HitSide::RIGHT); });
    CHECK(given == 0);
    CHECK(owner_team(depot.state, id) == 2);
}

TEST_CASE("a drum that explodes whooshes as its fires fly, at priority 5", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    depot.drum(id).entity.block.state = 1;
    depot.frame(id);
    const auto queued = depot.events.told<SoundQueued>();
    REQUIRE_FALSE(queued.empty());
    CHECK(queued.back().sound == wh::ids::Sound{wh::ids::EffectSample::PETROL});
    CHECK(queued.back().priority == 5);
    CHECK(queued.back().source.x == Fixed::from_int(20));
}

TEST_CASE("a drum knocks a fifth as loud as its speed", "[oil_drum]") {
    Depot depot;
    const ObjectId id = depot.put(20, 10);
    depot.drum(id).entity.block.speed_x = Fixed::from_raw(-0x50000);
    depot.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, depot.landscape, HitSide::DOWN); });
    const auto started = depot.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::OIL_DRUM_IMPACT});
    CHECK(started[0].volume.raw() == 0x10000);
}
