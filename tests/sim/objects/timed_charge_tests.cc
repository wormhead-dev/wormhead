// SPDX-License-Identifier: GPL-3.0-or-later
// Timed charges: the constructor, the frame's countdowns,
// gas, bubbles and explosion, the explosions and pushes it takes, its
// slots and its stream record.
#include <objects/timed_charge.hh>
#include <world/entities.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

TimedChargeSettings charge_settings() {
    return TimedChargeSettings{
        .spinning_sprite = 0x101, .burning_sprite = 0x102, .gas_strength = 8, .blast_strength = 40};
}

LaunchParams at(std::int32_t x, std::int32_t y, std::int32_t team = 1) {
    LaunchParams launch{};
    launch.team = team;
    launch.worm = 1;
    launch.x = Fixed::from_int(x);
    launch.y = Fixed::from_int(y);
    return launch;
}

// Teams 1 and 2 (worms at (130, 500) and (230, 500)) on the 64 pixel square
// test map, with the projectiles' launcher and four entity handles free.
struct Field : TestWorld {
    Field() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
        launcher = state.objects.add(root, listener);

        for (std::uint32_t slot = 0; slot < 4; ++slot) {
            state.data.handles.free_slots[slot] = 9 + slot;
        }

        state.data.handles.free_slot_count = 4;
        state.settings.logic_version = 500;
    }

    ObjectId launcher = NO_OBJECT;

    ObjectId place(const LaunchParams& launch, const TimedChargeSettings& settings = charge_settings()) {
        return construct_timed_charge(state, settings, launch);
    }

    TimedCharge& charge(ObjectId id) { return state.objects.get<TimedCharge>(id); }

    TimedChargeBlock& block(ObjectId id) { return charge(id).block; }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }

    // A charge whose first countdown has run out, burning with `fuse_ms`
    // left.
    ObjectId burning(const LaunchParams& launch, std::int32_t fuse_ms) {
        const ObjectId id = place(launch);
        block(id).spin_ms = 0;
        block(id).fuse_ms = fuse_ms;
        return id;
    }

    std::vector<ObjectId> clouds() {
        std::vector<ObjectId> found;

        for (const ObjectId child : state.objects.at(launcher).children.slots()) {
            if (child != NO_OBJECT && std::holds_alternative<GasCloud>(state.objects.at(child).kind)) {
                found.push_back(child);
            }
        }

        return found;
    }
};

}  // namespace

TEST_CASE("a timed charge joins the world under the launcher with two five-second countdowns", "[timed charge]") {
    Field field;
    LaunchParams launch = at(20, 10, 2);
    launch.speed_x = Fixed::from_raw(0x1234);
    launch.speed_y = Fixed::from_raw(-0x5678);
    launch.fuse_ms = 3000;
    const ObjectId id = field.place(launch);
    CHECK(field.state.objects.at(field.launcher).children.slots().back() == id);
    CHECK(field.state.world.layers[std::to_underlying(Layer::TIMED_CHARGES)].index_of(id) == 0u);
    const TimedChargeBlock& block = field.block(id);
    CHECK(block.launch == launch);
    CHECK(block.settings == charge_settings());
    CHECK(block.handle_slot == 12);
    CHECK(block.spin_ms == 5000);
    CHECK(block.fuse_ms == 5000);
    CHECK(block.fuse_total_ms == 5000);
    CHECK(block.floating == 0);
    CHECK(block.sunk == 0);
    CHECK(block.turn == 0);
    CHECK(block.gas_phase == 0);
    CHECK(block.bubble_phase == 0);
    const EntityBlock& entity = field.entity(id);
    CHECK(entity.layer == Layer::TIMED_CHARGES);
    CHECK(entity.shape == 2u);
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(10));
    CHECK(entity.speed_x == launch.speed_x);
    CHECK(entity.speed_y == launch.speed_y);
    CHECK(entity.collides_with == 0x421806u);
    // ((x + y) / 256 & 0xFFFF) / 20 + 0.8.
    CHECK(entity.buoyancy.raw() == ((30 << 16) / 256 & 0xFFFF) / 20 + 0xCCCC);
    CHECK(entity.bounce_x == Fixed::from_raw(0x9999));
    CHECK(entity.bounce_y == Fixed::from_raw(0x9999));
    CHECK(entity.friction == Fixed());
    CHECK(entity.mass == Fixed::from_int(1));
    CHECK(entity.steps_past_walls == 0);
    CHECK(entity.targetable == 1u);
    // It keeps the physics running.
    CHECK(field.state.data.frame.physics_countdown == 12);
    CHECK(owner_team(field.state, id) == 2);
}

TEST_CASE("the control rules add the swinging and floating worms to what a timed charge collides with",
          "[timed charge]") {
    for (const auto& [rules, layers] : {std::pair{1, 0x421806U}, std::pair{2, 0x421826U}, std::pair{8, 0x421836U}}) {
        Field field;
        field.state.setup.control_rules = static_cast<std::uint8_t>(rules);
        CHECK(field.entity(field.place(at(20, 10))).collides_with == layers);
    }
}

TEST_CASE("a timed charge needs the projectiles' launcher", "[timed charge]") {
    Field field;
    field.state.objects.get<EventListener>(field.launcher).keys.second = 0;
    CHECK(field.place(at(20, 10)) == NO_OBJECT);
    CHECK(field.state.unported.parts == std::vector<std::string_view>{"a timed charge without its launcher"});
}

TEST_CASE("a spinning charge turns, counts its first countdown down to 0 and keeps the physics running",
          "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 10));
    field.state.data.frame.physics_countdown = 0;
    field.frame(id);
    CHECK(field.block(id).turn == 1310);
    CHECK(field.block(id).spin_ms == 4980);
    CHECK(field.block(id).fuse_ms == 5000);
    CHECK(field.state.data.frame.physics_countdown == 12);
    // The camera looks at it as a weapon while it spins.
    CHECK(field.state.transient.camera_focus.by_reason[5].used == 1);
    // The countdown stops at 0, and the gas starts in the same frame; the
    // fuse burns from the next.
    field.block(id).spin_ms = 10;
    field.frame(id);
    CHECK(field.block(id).spin_ms == 0);
    CHECK(field.block(id).fuse_ms == 5000);
    CHECK(field.block(id).gas_phase == 59637);
    field.frame(id);
    CHECK(field.block(id).fuse_ms == 4980);
}

TEST_CASE("a burning charge counts its fuse down and gives off gas 10 pixels above it", "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(20, 30, 2), 1000);
    field.block(id).gas_phase = 0x10000 - 59637 - 1;
    field.frame(id);
    CHECK(field.block(id).fuse_ms == 980);
    CHECK(field.clouds().empty());
    CHECK(field.block(id).gas_phase == 0x10000 - 1);
    const std::uint32_t seed = field.state.data.random.match_random;
    field.frame(id);
    CHECK(field.block(id).gas_phase == 59637 - 1);
    const std::vector<ObjectId> clouds = field.clouds();
    REQUIRE(clouds.size() == 1);
    const GasCloudBlock& cloud = field.state.objects.get<GasCloud>(clouds[0]).block;
    CHECK(cloud.x == Fixed::from_int(20));
    CHECK(cloud.y == Fixed::from_int(20));
    CHECK(cloud.strength == 8);
    CHECK(cloud.team == 2);
    // The cloud draws its fading rate from the match's generator.
    CHECK(field.state.data.random.match_random != seed);
}

TEST_CASE("a charge whose gas phase passes 1.0 more than once gives off a cloud each time", "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(20, 30), 1000);
    field.block(id).gas_phase = 0x20000 - 59637;
    field.frame(id);
    CHECK(field.clouds().size() == 2);
    CHECK(field.block(id).gas_phase == 0);
}

TEST_CASE("without the launcher a charge's gas is reported", "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(20, 30), 1000);
    field.block(id).gas_phase = 0x10000;
    field.state.objects.get<EventListener>(field.launcher).keys.second = 0;
    field.frame(id);
    CHECK(field.state.unported.parts == std::vector<std::string_view>{"a timed charge's gas without its launcher"});
}

TEST_CASE("at the end of its fuse a charge explodes where it is and goes", "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(130, 505, 2), 20);
    const auto handles = field.state.data.handles.free_slot_count;
    field.state.data.frame.physics_countdown = 0;
    field.frame(id);
    CHECK(field.gone(id));
    CHECK(field.state.data.handles.free_slot_count == handles + 1U);
    CHECK(field.state.data.frame.physics_countdown == 12);
    // Team 1's worm beside it takes the blast.
    CHECK(field.worm(1, 1).entity.block.speed_y.raw() < 0);
    CHECK(field.clouds().empty());
}

TEST_CASE("a timed charge below the map's bottom is gone without exploding", "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(10, 10));
    field.entity(id).y = Fixed::from_int(1000);
    const auto handles = field.state.data.handles.free_slot_count;
    field.frame(id);
    CHECK(field.gone(id));
    CHECK(field.state.data.handles.free_slot_count == handles + 1U);
}

TEST_CASE("a charge under water bubbles, sinks through everything but the water and gives off no gas",
          "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(10, 10), 1000);
    field.entity(id).drowned = 1;
    field.block(id).bubble_phase = 0xC000;
    field.block(id).gas_phase = 0x10000;
    const std::uint32_t secondary = field.state.data.random.secondary_random;
    field.frame(id);
    CHECK(field.block(id).bubble_phase == 0);
    CHECK(field.block(id).sunk == 1);
    CHECK(field.entity(id).collides_with == layer_bit(Layer::WATER));
    CHECK(field.clouds().empty());
    CHECK(field.block(id).gas_phase == 0x10000);
    wh::math::Lcg bubble(secondary);
    bubble.next();
    CHECK(field.state.data.random.secondary_random == bubble.state());
    CHECK(field.events.told<BubbleReleased>() ==
          std::vector{BubbleReleased{.x = field.entity(id).x,
                                     .y = field.entity(id).y,
                                     .sizing = BubbleSizing::HIGH_QUARTER,
                                     .water_line = field.state.data.frame.water_level,
                                     .secondary_random = secondary}});
    // Sunk already, its layers stay.
    field.entity(id).collides_with = 1;
    field.frame(id);
    CHECK(field.entity(id).collides_with == 1u);
}

TEST_CASE("a moving charge, or one under water, keeps the camera on it as a weapon or a sunk one", "[timed charge]") {
    for (const bool drowned : {false, true}) {
        Field field;
        const ObjectId id = field.burning(at(10, 10), 1000);
        field.entity(id).speed_x = Fixed::from_raw(1);
        field.entity(id).drowned = drowned ? 1 : 0;
        field.frame(id);
        // The burning fuse's look is a weapon's either way.
        CHECK(field.state.transient.camera_focus.by_reason[5].used == 1);
        CHECK(field.state.transient.camera_focus.by_reason[10].used == (drowned ? 1 : 0));
    }
}

TEST_CASE("a charge that starts to float splashes if it fell in faster than a pixel a frame", "[timed charge]") {
    for (const std::int32_t speed : {0x10000, 0x10001}) {
        Field field;
        const ObjectId id = field.place(at(10, 10));
        field.entity(id).halve_impulse = 1;
        field.entity(id).speed_y = Fixed::from_raw(speed);
        field.frame(id);
        CHECK(field.block(id).floating == 1);
        const auto queued = field.events.told<SoundQueued>();
        REQUIRE(queued.size() == (speed > 0x10000 ? 1U : 0U));

        if (!queued.empty()) {
            CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::SPLASH});
            CHECK(queued[0].priority == 5);
        }

        field.frame(id);
        CHECK(field.events.told<SoundQueued>().size() == queued.size());
        field.entity(id).halve_impulse = 0;
        field.frame(id);
        CHECK(field.block(id).floating == 0);
    }
}

TEST_CASE("an explosion pushes a charge, stops it across and clears the sender's word 5 at any version",
          "[timed charge]") {
    for (const std::int32_t version : {77, 500}) {
        Field field;
        field.state.settings.logic_version = version;
        const ObjectId id = field.place(at(20, 20));
        field.entity(id).speed_x = Fixed::from_int(3);
        Payload words = payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, 1, 0});
        field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
        CHECK(words[5] == 0);
        CHECK(field.entity(id).speed_y.raw() < 0);
        CHECK(field.entity(id).speed_x == Fixed());
    }
}

TEST_CASE("an explosion with no buffer of the sender's pushes a charge all the same", "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 20));
    field.entity(id).speed_x = Fixed::from_int(3);
    const Payload words = payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, 1, 0});
    field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE});
    CHECK(field.entity(id).speed_y.raw() < 0);
    CHECK(field.entity(id).speed_x == Fixed());
}

TEST_CASE("a charge's drawing and other messages leave it as it was", "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 20));
    field.entity(id).speed_x = Fixed::from_int(3);
    const std::int32_t spin = field.block(id).spin_ms;
    field.deliver(id, Message{.id = MessageId::RENDER});
    field.deliver(id, Message{.id = MessageId::ANNOUNCE});
    CHECK(field.block(id).spin_ms == spin);
    CHECK(field.entity(id).speed_x == Fixed::from_int(3));
    CHECK(field.entity(id).x == Fixed::from_int(20));
}

TEST_CASE("a sunk charge takes no explosion and no push", "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 20));
    field.block(id).sunk = 1;
    field.entity(id).speed_x = Fixed::from_int(3);
    Payload words = payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, 1, 0});
    field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
    CHECK(words[5] == 1);
    const Push strike{.kind = PushKind::DRILL, .x = {}, .y = {}, .dx = 0x10000, .dy = 0x20000, .damage = 0, .team = 1};
    field.send(id, MessageId::PUSH, encode(strike));
    CHECK(field.entity(id).speed_x == Fixed::from_int(3));
    CHECK(field.entity(id).speed_y == Fixed());
}

TEST_CASE("a strike pushes a charge as any entity, then stops it across", "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 20));
    const Push strike{.kind = PushKind::DRILL, .x = {}, .y = {}, .dx = 0x10000, .dy = 0x20000, .damage = 0, .team = 1};
    field.send(id, MessageId::PUSH, encode(strike));
    CHECK(field.entity(id).speed_x == Fixed());
    CHECK(field.entity(id).speed_y == Fixed::from_int(2));
}

TEST_CASE("a charge's clink is a mine's, a fifth as loud as its speed, before it collides as any entity",
          "[timed charge]") {
    Field field;
    const ObjectId id = field.place(at(20, 20));
    field.entity(id).speed_x = Fixed::from_raw(-0x50000);
    field.entity(id).speed_y = Fixed::from_raw(0x14000);
    bool counted = false;
    field.with_delivery(
        [&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, field.landscape, HitSide::DOWN); });
    CHECK(counted);
    const auto started = field.events.told<SoundStarted>();
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::MINE_IMPACT});
    CHECK(started[0].volume.raw() == (0x50000 + 0x14000) / 5);
    CHECK(started[0].slot.owner == id);
}

TEST_CASE("a timed charge's stream record is its tag 9 and 0x60 bytes, read back as written", "[timed charge]") {
    Field field;
    const ObjectId id = field.burning(at(20, 30, 2), 1234);
    field.block(id).turn = 7;
    field.block(id).gas_phase = 0x8000;
    const StateImage image = write_state(field.state);
    const auto read = read_state(image, field.state.settings);
    REQUIRE(read.has_value());
    std::vector<TimedChargeBlock> blocks;

    for (const auto& node : read.value().objects) {
        if (const auto* charge = std::get_if<TimedCharge>(&node.kind)) {
            blocks.push_back(charge->block);
        }
    }

    REQUIRE(blocks.size() == 1);
    CHECK(blocks[0] == field.block(id));
    CHECK(write_state(read.value()) == image);
}
