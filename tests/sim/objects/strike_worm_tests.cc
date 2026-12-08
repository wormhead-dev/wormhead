// SPDX-License-Identifier: GPL-3.0-or-later
// Strike worms: the constructor, the frame with its states,
// the explosions it takes, its collision slots, its skim and its stream
// record.
#include <objects/crate.hh>
#include <objects/strike_worm.hh>
#include <world/entities.hh>

#include <wh/math/angle.hh>
#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/state/state_stream.hh>

#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <initializer_list>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::ids::EffectSample;
using wh::ids::SpeechCategory;
using wh::ids::SpeechLine;
using wh::math::Fixed;
using State = StrikeWormState;

namespace {

constexpr std::uint8_t VOICE_FIELD = 2;

// Teams 1 and 2 on the 64 pixel square test map, 64 pixels between its
// sides, with the projectiles' launcher, four entity handles free and the
// worm sprites timed still.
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
        state.setup.map_width = 64;
        state.setup.map_right = Fixed::from_int(64);
        state.setup.shapes[5] = testing::solid_shape(1, 1);

        for (const std::int32_t glyph : {148, 149, 185, 272, 275, 292, 295, 298, 385, 506, 513, 640}) {
            state.setup.glyphs[static_cast<std::size_t>(glyph)] = GlyphTiming{.speed = 0, .wraps = 0, .divisor = 1};
        }
    }

    ObjectId launcher = NO_OBJECT;

    ObjectId place(std::int32_t x, std::int32_t y, std::int32_t team = 2, Fixed speed_x = {}) {
        return construct_strike_worm(state, launcher, team, 1, Fixed::from_int(x), Fixed::from_int(y), speed_x);
    }

    StrikeWorm& strike_worm(ObjectId id) { return state.objects.get<StrikeWorm>(id); }

    StrikeWormBlock& block(ObjectId id) { return strike_worm(id).block; }

    State state_of(ObjectId id) { return static_cast<State>(entity(id).state); }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void explode_at(ObjectId id, std::int32_t x, std::int32_t y, std::int32_t push_percent, std::int32_t strength) {
        Payload words =
            payload_of({1, Fixed::from_int(x).raw(), Fixed::from_int(y).raw(), push_percent, strength, 1, 0});
        deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
    }

    bool confirm(ObjectId id, ObjectId other, HitSide direction) {
        bool counted = false;
        with_delivery([&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, other, direction); });
        return counted;
    }

    // Its body shows `glyph` at `value`, still.
    void show(ObjectId id, std::int32_t glyph, std::int32_t value = 0) {
        AnimationBlock& animation = strike_worm(id).animation;
        animation = {};
        animation.glyph = glyph;
        animation.value = value;
        animation.divisor = 1;
    }

    // Its handle's age, which a touch sets back to 0.
    std::uint32_t& handle_age(ObjectId id) {
        return state.data.handles.handle_to_slot[static_cast<std::size_t>(block(id).handle_slot)];
    }

    std::vector<SoundStarted> voice() {
        std::vector<SoundStarted> said;

        for (const SoundStarted& started : events.told<SoundStarted>()) {
            if (started.slot.field == VOICE_FIELD) {
                said.push_back(started);
            }
        }

        return said;
    }
};

wh::ids::Sound line(std::uint8_t team, SpeechCategory category) { return SpeechLine{.team = team, .line = category}; }

// The match generator's next draw from `seed` on `frame`.
std::uint32_t next_draw(std::uint32_t seed, std::uint32_t frame) {
    wh::math::MatchRandom random(seed);
    return random.next(frame);
}

}  // namespace

TEST_CASE("a strike worm joins the moving worms under its owner, rolling and facing the map's middle",
          "[strike worm]") {
    Field field;
    field.state.data.frame.frame = 77;
    const ObjectId id = field.place(20, 10, 2, Fixed::from_raw(0x12345));
    CHECK(field.state.objects.at(field.launcher).children.slots().back() == id);
    CHECK(field.state.world.layers[std::to_underlying(Layer::MOVING_WORMS)].index_of(id) == 0u);
    const StrikeWormBlock& block = field.block(id);
    CHECK(block.team == 2);
    CHECK(block.slot == 1);
    CHECK(block.handle_slot == 12);
    CHECK(block.probe_ground == 1);
    CHECK(block.facing_frame == 77);
    CHECK(block.facing == 1);
    CHECK(block.layers == 0x420C06u);
    const EntityBlock& entity = field.entity(id);
    CHECK(entity.layer == Layer::MOVING_WORMS);
    CHECK(entity.shape == 3u);
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(10));
    CHECK(entity.speed_x == Fixed::from_raw(0x12345));
    CHECK(entity.speed_y == Fixed());
    CHECK(entity.collides_with == 0x420C06u);
    // ((x + y) / 256 & 0xFFFF) / 20 + 0.75.
    CHECK(entity.buoyancy.raw() == ((30 << 16) / 256 & 0xFFFF) / 20 + 0xC000);
    CHECK(entity.bounce_x == Fixed::from_raw(0x9999));
    CHECK(entity.bounce_y == Fixed::from_raw(0x6666));
    CHECK(entity.splash_factor == Fixed::from_int(2));
    CHECK(entity.steps_past_walls == 1);
    CHECK(entity.targetable == 1u);
    CHECK(entity.angle == 0u);
    CHECK(field.state_of(id) == State::ROLLING);
    CHECK(field.strike_worm(id).animation.glyph == 148);
    CHECK(owner_team(field.state, id) == 2);
    // On the right half it faces left.
    CHECK(field.block(field.place(32, 10)).facing == -1);
}

TEST_CASE("the control rules add the swinging and jumping worms to what a strike worm collides with", "[strike worm]") {
    for (const auto& [rules, layers] : {std::pair{1, 0x420C06U}, std::pair{2, 0x420C26U}, std::pair{8, 0x420C36U}}) {
        Field field;
        field.state.setup.control_rules = static_cast<std::uint8_t>(rules);
        const ObjectId id = field.place(20, 10);
        CHECK(field.block(id).layers == layers);
        CHECK(field.entity(id).collides_with == layers);
    }
}

TEST_CASE("a strike worm at rest dies: its death sprite, its last words, and it stops", "[strike worm]") {
    for (const State resting : {State::RESTING, State::UNKNOWN_139}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(resting);
        field.entity(id).spin = 5;
        field.handle_age(id) = 3;
        const std::uint32_t seed = field.state.data.random.match_random;
        field.frame(id);
        CHECK(field.state_of(id) == State::DYING);
        CHECK(field.strike_worm(id).animation.glyph == 506);
        CHECK(field.entity(id).spin == 0);
        CHECK(field.handle_age(id) == 0u);
        CHECK(field.block(id).last_words == 0);
        const std::uint32_t drawn = next_draw(seed, field.state.data.frame.frame);
        const auto queued = field.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == line(2, (drawn & 0x10000) != 0 ? SpeechCategory::BYE_BYE : SpeechCategory::OH_DEAR));
        CHECK(queued[0].priority == 3);
    }
}

TEST_CASE("its last words are \"Bye bye\" with bit 16 of the draw set and \"Oh dear\" without", "[strike worm]") {
    for (const bool bye : {true, false}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::RESTING);
        std::uint32_t seed = 0;
        while (((next_draw(seed, field.state.data.frame.frame) & 0x10000) != 0) != bye) {
            ++seed;
        }

        field.state.data.random.match_random = seed;
        field.frame(id);
        const auto queued = field.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == line(2, bye ? SpeechCategory::BYE_BYE : SpeechCategory::OH_DEAR));
    }
}

TEST_CASE("still on the ground, a strike worm active this frame or pushed on does not die", "[strike worm]") {
    for (const bool active : {true, false}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::RESTING);

        if (active) {
            field.entity(id).active_this_tick = 1;
        } else {
            field.entity(id).accelerated = 1;
        }

        field.frame(id);
        CHECK(field.state_of(id) == State::RESTING);
    }
}

TEST_CASE("a dying strike worm whose sprite is not yet its death waits", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::DYING);
    field.show(id, 148, 0x10000);
    field.frame(id);
    CHECK_FALSE(field.gone(id));
    CHECK(field.events.told<SoundQueued>().empty());
}

TEST_CASE("afloat, a strike worm's dust and smoke start again from nothing", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).halve_impulse = 1;
    field.block(id).dust = 0x8000;
    field.block(id).smoke = 0x8000;
    field.block(id).dust_rate = 0x10000;
    field.frame(id);
    CHECK(field.block(id).dust == 0);
    CHECK(field.block(id).smoke == 0);
    CHECK(field.events.told<DustPuffed>().empty());
}

TEST_CASE("a strike worm takes the crates it touches for its team's worm, all of them from logic version 434",
          "[strike worm]") {
    for (const auto& [logic, left] : {std::pair{500, 0U}, std::pair{433, 1U}}) {
        Field field;
        field.state.settings.logic_version = logic;

        for (std::uint32_t slot = 0; slot < 6; ++slot) {
            field.state.data.handles.free_slots[slot] = 9 + slot;
        }

        field.state.data.handles.free_slot_count = 6;
        const ObjectId id = field.place(20, 20);
        field.entity(id).speed_x = Fixed::from_int(1);
        std::vector<ObjectId> crates;

        for (std::int32_t crate = 0; crate < 2; ++crate) {
            CrateContents contents{};
            contents.kind = CrateKind::WEAPON;
            contents.weapon = Weapon::BAZOOKA;
            contents.amount = 1;
            contents.drop_x = Fixed::from_int(20);
            contents.drop_y = Fixed::from_int(20);
            field.with_delivery([&](MatchDelivery& delivery) {
                crates.push_back(spawn_crate(delivery, contents, CrateEntry::PARACHUTE));
            });
        }

        field.frame(id);
        CHECK(static_cast<std::uint32_t>(
                  std::ranges::count_if(crates, [&](ObjectId crate) { return !field.gone(crate); })) == left);
    }
}

TEST_CASE("a moving strike worm does not rest", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::RESTING);
    field.entity(id).speed_x = Fixed::from_raw(1);
    field.frame(id);
    CHECK(field.state_of(id) == State::RESTING);
}

TEST_CASE("a dying strike worm says its last words again once and explodes 10 pixels below at its end",
          "[strike worm]") {
    Field field;
    const ObjectId id = field.place(130, 480, 2);
    field.entity(id).state = std::to_underlying(State::DYING);
    field.show(id, 506, 0x8D78);
    field.state.data.frame.physics_countdown = 0;
    field.frame(id);
    CHECK(field.events.told<SoundQueued>().empty());
    CHECK(field.state.data.frame.physics_countdown == 12);
    field.show(id, 506, 0x8D79);
    field.frame(id);
    CHECK(field.events.told<SoundQueued>().size() == 1);
    CHECK(field.block(id).last_words == 1);
    field.frame(id);
    CHECK(field.events.told<SoundQueued>().size() == 1);
    CHECK_FALSE(field.gone(id));
    const auto handles = field.state.data.handles.free_slot_count;
    field.show(id, 506, 0x10000);
    field.frame(id);
    CHECK(field.gone(id));
    CHECK(field.state.data.handles.free_slot_count == handles + 1U);
    // Team 1's worm at (130, 500) takes the blast at (130, 490).
    CHECK(field.worm(1, 1).entity.block.speed_y != Fixed());
}

TEST_CASE("a strike worm below the map's bottom is gone, its sounds stopped", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).y = Fixed::from_int(1000);
    field.frame(id);
    CHECK(field.gone(id));
    std::vector<std::uint8_t> stopped;

    for (const SoundStopped& stop : field.events.told<SoundStopped>()) {
        CHECK(stop.slot.owner == id);
        stopped.push_back(stop.slot.field);
    }

    CHECK(stopped == std::vector<std::uint8_t>{1, 2, 0});
}

TEST_CASE("a drowned strike worm drowns, sinks through everything but the water and lets bubbles go", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).drowned = 1;
    field.block(id).facing = -1;
    field.block(id).dust = 0x8000;
    field.frame(id);
    CHECK(field.state_of(id) == State::DROWNING);
    CHECK(field.strike_worm(id).animation.glyph == 640);
    CHECK(field.entity(id).collides_with == layer_bit(Layer::WATER));
    CHECK(field.state.transient.camera_focus.level == 9);
    CHECK(field.block(id).dust == 0);
    // The camera looks at it as a sunk weapon.
    CHECK(field.state.transient.camera_focus.by_reason[10].used == 1);
    // A bubble every fourth frame, 3 pixels ahead of it and 5 up.
    field.block(id).bubbles = 0xC000;
    const std::uint32_t secondary = field.state.data.random.secondary_random;
    field.frame(id);
    CHECK(field.block(id).bubbles == 0);
    CHECK(field.events.told<BubbleReleased>() ==
          std::vector{BubbleReleased{.x = Fixed::from_int(17),
                                     .y = Fixed::from_int(5),
                                     .speed_x = Fixed::from_int(-3),
                                     .sizing = BubbleSizing::LOW_QUARTER,
                                     .water_line = field.state.data.frame.water_level,
                                     .secondary_random = secondary}});
}

TEST_CASE("its dust and smoke puff each time they pass 1.0 while their rates run down", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    StrikeWormBlock& block = field.block(id);
    block.dust = 0xF000;
    block.dust_rate = 0x10000;
    block.smoke = 0xF000;
    block.smoke_rate = 0x4000;
    field.frame(id);
    CHECK(block.dust == 0xF000 + 0x4000 - 0x10000);
    CHECK(block.dust_rate == 0x10000 - 6553);
    CHECK(block.smoke == 0xF000 + 0x2000 - 0x10000);
    CHECK(block.smoke_rate == 0x4000 - 3276);
    CHECK(field.events.told<DustPuffed>() ==
          std::vector{DustPuffed{.running = false, .x = Fixed::from_int(20), .y = Fixed::from_int(10), .rate = 0x10000},
                      DustPuffed{.running = true, .x = Fixed::from_int(20), .y = Fixed::from_int(10), .rate = 0x4000}});
    block.dust_rate = 6553;
    block.smoke_rate = 3000;
    field.frame(id);
    CHECK(block.dust_rate == 0);
    CHECK(block.smoke_rate == 0);
}

TEST_CASE("a fall or a slide as fast as 8 pixels a frame turns into a roll", "[strike worm]") {
    for (const State moving : {State::FALLING, State::SLIDING}) {
        for (const std::int32_t speed : {0x7FFFF, 0x80000}) {
            Field field;
            const ObjectId id = field.place(20, 10);
            field.entity(id).state = std::to_underlying(moving);
            field.entity(id).speed_y = Fixed::from_raw(speed);
            field.entity(id).angle = 0x1234;
            field.frame(id);
            CHECK((field.state_of(id) == State::ROLLING) == (speed == 0x80000));
        }
    }
}

TEST_CASE("a landing ends in breathing at rest once its sprite has run", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::LANDING);
    field.block(id).peak_speed_x = 5;
    field.block(id).probe_ground = 0;
    field.show(id, 272, 0xFFFF);
    field.frame(id);
    CHECK(field.state_of(id) == State::LANDING);
    field.show(id, 272, 0x10000);
    field.frame(id);
    CHECK(field.state_of(id) == State::RESTING);
    CHECK(field.strike_worm(id).animation.glyph == 185);
    CHECK(field.block(id).peak_speed_x == 0);
}

TEST_CASE("a slide that stops lands, on the slide's end, the fast one past 8 pixels a frame of fall", "[strike worm]") {
    for (const std::int32_t peak : {0x80000, 0x80001}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::SLIDING);
        field.block(id).peak_speed_y = peak;
        field.frame(id);
        CHECK(field.state_of(id) == State::LANDED);
        CHECK(field.strike_worm(id).animation.glyph == (peak > 0x80000 ? 298 : 295));
        CHECK(field.block(id).hard_landing == 0);
        CHECK(field.voice().empty());
    }
}

TEST_CASE("a landing from firing in the air shows the jet pack's back", "[strike worm]") {
    Field field;
    field.solid(0, 13, 64, 64);
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::FALLING);
    field.show(id, 384);
    CHECK(field.confirm(id, field.landscape, HitSide::DOWN));
    CHECK(field.state_of(id) == State::LANDING);
    CHECK(field.strike_worm(id).animation.glyph == 385);
}

TEST_CASE("a falling strike worm hit from the side lands only when it is not rising fast", "[strike worm]") {
    for (const std::int32_t rising : {0, -0x10000}) {
        Field field;
        field.solid(0, 13, 64, 64);
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::FALLING);
        field.entity(id).speed_y = Fixed::from_raw(rising);
        CHECK(field.confirm(id, field.landscape, HitSide::NONE));
        CHECK((field.state_of(id) == State::LANDING) == (rising == 0));
    }
}

TEST_CASE("a strike worm in state IDLE_BLOCKED sent to rest past the map's side keeps its sprite", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = 139;
    field.entity(id).x = Fixed::from_raw(-0x100001);
    field.entity(id).speed_x = Fixed::from_int(-1);
    field.entity(id).projectile_physics = 1;
    field.show(id, 149);
    field.frame(id);
    CHECK(field.state_of(id) == State::RESTING);
    CHECK(field.strike_worm(id).animation.glyph == 149);
}

TEST_CASE("past the map's right side it says \"Nooo\" and, not in an arc, keeps its state", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).x = Fixed::from_raw(Fixed::from_int(64).raw() + 0x100001);
    field.entity(id).speed_x = Fixed::from_int(1);
    field.frame(id);
    CHECK(field.block(id).off_map == 1);
    CHECK(field.state_of(id) == State::ROLLING);
    CHECK(field.voice().size() == 1);
}

TEST_CASE("at rest on the ground a strike worm probes the slope under it once", "[strike worm]") {
    Field field;
    field.solid(0, 13, 64, 64);
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::LANDED);
    field.show(id, 295);
    REQUIRE(field.block(id).probe_ground == 1);
    field.frame(id);
    CHECK(field.block(id).probe_ground == 0);
}

TEST_CASE("after a hard landing it pops as it gets up, once", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::LANDED);
    field.block(id).hard_landing = 1;
    field.show(id, 292, 0xAC67);
    field.frame(id);
    CHECK(field.voice().empty());
    field.show(id, 292, 0xAC68);
    field.frame(id);
    const auto said = field.voice();
    REQUIRE(said.size() == 1);
    CHECK(said[0].sound == wh::ids::Sound{EffectSample::WORM_POP});
    CHECK(said[0].priority == 3);
    CHECK(field.block(id).hard_landing == 0);
    field.frame(id);
    CHECK(field.voice().size() == 1);
}

TEST_CASE("a rolling strike worm's sprite turns with its angle, a flying one's along its speed", "[strike worm]") {
    Field field;
    const ObjectId rolling = field.place(20, 10);
    field.block(rolling).facing = -1;
    field.entity(rolling).angle = 0x12345;
    field.show(rolling, 148);
    field.frame(rolling);
    CHECK(field.strike_worm(rolling).animation.value == -0x2345);

    const ObjectId flying = field.place(20, 10);
    field.entity(flying).state = std::to_underlying(State::FLYING);
    field.block(flying).facing = 1;
    field.entity(flying).speed_x = Fixed::from_int(-2);
    field.entity(flying).speed_y = Fixed::from_int(-2);
    field.show(flying, 149);
    field.frame(flying);
    CHECK(field.block(flying).facing == -1);
    // Up and to the left: atan2(-2, 2), an eighth of a turn short of a whole
    // one, doubled, folded back under a turn and scaled by 0xFFFF / 0x10000.
    const std::int32_t doubled = 2 * wh::math::atan2(Fixed::from_int(-2), Fixed::from_int(2)).units;
    REQUIRE(doubled > 0x10000);
    CHECK(field.strike_worm(flying).animation.value ==
          static_cast<std::int32_t>((0xFFFFLL * (0x20000 - doubled)) >> 16));
}

TEST_CASE("a rolling strike worm showing another sprite does not turn it", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).angle = 0x12345;
    field.show(id, 149, 7);
    field.frame(id);
    CHECK(field.strike_worm(id).animation.value == 7);
}

TEST_CASE("a skimming strike worm turns to face its speed and its sprite along it, under a quarter turn as it is",
          "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::SKIMMING);
    field.block(id).facing = -1;
    field.entity(id).speed_x = Fixed::from_int(2);
    field.entity(id).speed_y = Fixed::from_int(-2);
    field.show(id, 149);
    field.frame(id);
    CHECK(field.block(id).facing == 1);
    const std::int32_t doubled = 2 * wh::math::atan2(Fixed::from_int(2), Fixed::from_int(2)).units;
    REQUIRE(doubled <= 0x10000);
    CHECK(field.strike_worm(id).animation.value == static_cast<std::int32_t>((0xFFFFLL * doubled) >> 16));
}

TEST_CASE("a flying strike worm keeps its sprite still when it stops or shows another one", "[strike worm]") {
    for (const auto& [glyph, speed_y] : {std::pair{149, 0}, std::pair{149, 1}, std::pair{148, 1}}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::FLYING);
        field.entity(id).speed_y = Fixed::from_raw(speed_y);
        field.show(id, glyph, 5);
        field.frame(id);
        CHECK((field.strike_worm(id).animation.value == 5) == (glyph != 149 || speed_y == 0));
    }
}

TEST_CASE("past the map's side a strike worm says \"Nooo\" once, and an arc stops", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).x = Fixed::from_raw(-0x100001);
    field.entity(id).projectile_physics = 1;
    field.entity(id).state = std::to_underlying(State::FLYING);
    field.frame(id);
    CHECK(field.block(id).off_map == 1);
    CHECK(field.state_of(id) == State::RESTING);
    const auto said = field.voice();
    REQUIRE(said.size() == 1);
    CHECK(said[0].sound == line(2, SpeechCategory::NOOO));
    CHECK(field.state.transient.camera_focus.by_reason[8].used == 1);
    // Still past it, moving, it says nothing more.
    field.entity(id).speed_x = Fixed::from_raw(1);
    field.frame(id);
    CHECK(field.voice().size() == 1);
    CHECK(field.block(id).off_map == 1);
    field.entity(id).x = Fixed::from_raw(-0x100000);
    field.frame(id);
    CHECK(field.block(id).off_map == 0);
}

TEST_CASE("its slope side follows the ground's slope against its facing", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    StrikeWormBlock& block = field.block(id);
    block.probe_ground = 0;
    block.facing = -1;
    block.ground_slope = -21627;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::DOWNHILL);
    block.ground_slope = -1;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::DOWNHILL);
    block.ground_slope = 0;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::LEVEL);
    block.ground_slope = 21627;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::UPHILL);
    block.ground_slope = 1;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::UPHILL);
    block.ground_slope = 0;
    field.frame(id);
    CHECK(block.slope_direction == SlopeStance::LEVEL);
}

TEST_CASE("an explosion sheds a strike worm's plain particles and sets it rolling or flying", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 20);
    field.block(id).facing = 1;
    const std::uint32_t seed = field.state.data.random.match_random;
    Payload words = payload_of({1, Fixed::from_int(23).raw(), Fixed::from_int(25).raw(), 100, 50, 1, 0});
    field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
    CHECK(field.entity(id).impulse_total == 0);
    const auto shed = field.events.told<ParticlesShed>();
    REQUIRE(shed.size() == 1);
    CHECK_FALSE(shed[0].jitter);
    CHECK(shed[0].x == Fixed::from_int(20));
    CHECK(shed[0].y == Fixed::from_int(20));
    CHECK(shed[0].spread == shed[0].hit / 20);
    // Three draws a particle.
    std::uint32_t drawn = seed;

    for (std::int32_t draw = 0; draw < 3 * (2 * shed[0].spread + 1); ++draw) {
        drawn = next_draw(drawn, field.state.data.frame.frame);
    }

    CHECK(field.state.data.random.match_random == drawn);
    const std::int32_t speed_x = field.entity(id).speed_x.raw();
    const std::int32_t speed = std::abs(speed_x) + std::abs(field.entity(id).speed_y.raw());
    CHECK(field.state_of(id) == (speed < 0x70000 ? State::ROLLING : State::FLYING));
    CHECK(field.block(id).facing == (speed_x < -26214 ? -1 : 1));
}

TEST_CASE("a weak blast sets a strike worm rolling; one out of reach does nothing", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 20);
    field.block(id).facing = -1;
    field.entity(id).state = std::to_underlying(State::LANDED);
    // From its left, it is pushed to the right.
    field.explode_at(id, 17, 22, 5, 100);
    const std::int32_t speed_x = field.entity(id).speed_x.raw();
    REQUIRE(std::abs(speed_x) + std::abs(field.entity(id).speed_y.raw()) < 0x70000);
    CHECK(field.state_of(id) == State::ROLLING);
    CHECK(field.block(id).facing == (speed_x > 26214 ? 1 : -1));

    Field quiet;
    const ObjectId far = quiet.place(20, 20);
    quiet.entity(far).state = std::to_underlying(State::LANDED);
    quiet.explode_at(far, 60, 60, 50, 5);
    CHECK(quiet.events.told<ParticlesShed>().empty());
    CHECK(quiet.state_of(far) == State::LANDED);
}

TEST_CASE("a blast straight under a strike worm leaves its facing", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 20);
    field.block(id).facing = -1;
    field.explode_at(id, 20, 25, 50, 100);
    REQUIRE(std::abs(field.entity(id).speed_x.raw()) <= 26214);
    CHECK(field.block(id).facing == -1);
}

TEST_CASE("a floating strike worm's hit is halved and it keeps its state; a dying or drowning one takes none",
          "[strike worm]") {
    Field field;
    const ObjectId afloat = field.place(20, 20);
    field.entity(afloat).halve_impulse = 1;
    field.entity(afloat).state = std::to_underlying(State::LANDED);
    Payload words = payload_of({1, Fixed::from_int(23).raw(), Fixed::from_int(25).raw(), 100, 50, 1, 0});
    field.deliver(afloat, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
    CHECK(field.state_of(afloat) == State::LANDED);

    for (const State still : {State::DYING, State::DROWNING}) {
        const ObjectId id = field.place(20, 20);
        field.entity(id).state = std::to_underlying(still);
        field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
        CHECK(field.entity(id).speed_x == Fixed());
        CHECK(field.entity(id).speed_y == Fixed());
        CHECK(field.state_of(id) == still);
    }
}

TEST_CASE("a moving worm pushes a strike worm across and it says an \"ow\"", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 20);
    const ObjectId mover = field.add_stone(24, 20, layer_bit(Layer::LANDSCAPE), Layer::MOVING_WORMS);
    field.entity(mover).speed_x = Fixed::from_int(-2);
    std::int32_t result = 0;
    field.with_delivery([&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, mover, HitSide::NONE); });
    CHECK(result == 1);
    CHECK(field.entity(id).speed_x.raw() < 0);
    const auto said = field.voice();
    REQUIRE(said.size() == 1);
    const auto* spoken = std::get_if<SpeechLine>(&said[0].sound);
    REQUIRE(spoken != nullptr);
    CHECK(spoken->team == 2);
    CHECK(spoken->line >= SpeechCategory::OW1);
    CHECK(std::to_underlying(spoken->line) <= std::to_underlying(SpeechCategory::OW1) + 2);
}

TEST_CASE("a jumping worm more than 8 pixels below a strike worm, steeply, sets it rolling at its fall",
          "[strike worm]") {
    for (const std::int32_t across : {0, 9}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::RESTING);
        field.entity(id).speed_x = Fixed::from_int(1);
        const ObjectId jumper = field.add_stone(20 + across, 19, layer_bit(Layer::LANDSCAPE), Layer::JUMPING_WORMS);
        field.entity(jumper).speed_y = Fixed::from_int(-3);
        std::int32_t result = 0;
        field.with_delivery(
            [&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, jumper, HitSide::NONE); });

        if (across == 0) {
            CHECK(result == 1);
            CHECK(field.state_of(id) == State::ROLLING);
            CHECK(field.entity(id).speed_y == Fixed::from_int(-3));
            CHECK(field.entity(id).speed_x == Fixed());
        } else {
            // As steep as 45 degrees, it is not hit at rest.
            CHECK(result == 0);
            CHECK(field.state_of(id) == State::RESTING);
        }
    }
}

TEST_CASE("a strike worm is not hit by what is not an entity, nor by a jumping worm beside it", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::RESTING);
    std::int32_t result = 1;
    field.with_delivery(
        [&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, NO_OBJECT, HitSide::NONE); });
    CHECK(result == 0);
    const ObjectId jumper = field.add_stone(24, 12, layer_bit(Layer::LANDSCAPE), Layer::JUMPING_WORMS);
    field.with_delivery([&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, jumper, HitSide::NONE); });
    CHECK(result == 0);
}

TEST_CASE("a skimming strike worm is hit as any entity", "[strike worm]") {
    std::array<std::int32_t, 2> results{};

    for (const State state : {State::ROLLING, State::SKIMMING}) {
        Field field;
        const ObjectId id = field.place(20, 20);
        field.entity(id).state = std::to_underlying(state);
        const ObjectId stone = field.add_stone(24, 20);
        field.entity(stone).speed_x = Fixed::from_int(-2);
        field.with_delivery([&](MatchDelivery& delivery) {
            results[state == State::ROLLING ? 0 : 1] = respond_to_hit(delivery, id, stone, HitSide::NONE);
        });
    }

    CHECK(results[0] == results[1]);
}

TEST_CASE("a strike worm at rest is not hit by what moves into it", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 20);
    field.entity(id).state = std::to_underlying(State::RESTING);
    const ObjectId stone = field.add_stone(24, 20);
    std::int32_t result = 1;
    field.with_delivery([&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, stone, HitSide::NONE); });
    CHECK(result == 0);
}

TEST_CASE("a falling strike worm hit from above stops and says an \"ow\"", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::FALLING);
    field.entity(id).speed_x = Fixed::from_int(1);
    field.entity(id).speed_y = Fixed::from_int(2);
    field.entity(id).spin = 9;
    bool counted = false;
    field.with_delivery(
        [&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, field.landscape, HitSide::UP); });
    CHECK(counted);
    CHECK(field.entity(id).speed_x == Fixed());
    CHECK(field.entity(id).speed_y == Fixed());
    CHECK(field.entity(id).spin == 0);
    CHECK(field.voice().size() == 1);
}

TEST_CASE("a falling strike worm lands on ground below it, hard from 6 pixels a frame", "[strike worm]") {
    for (const std::int32_t fall : {0x5FFFF, 0x60000}) {
        Field field;
        field.solid(0, 13, 64, 64);
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::FALLING);
        field.entity(id).speed_y = Fixed::from_raw(fall);
        bool counted = false;
        field.with_delivery(
            [&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, field.landscape, HitSide::DOWN); });
        CHECK(counted);
        CHECK(field.state_of(id) == State::LANDING);
        CHECK(field.strike_worm(id).animation.glyph == (fall == 0x60000 ? 275 : 272));
        CHECK(field.entity(id).speed_y == Fixed());
    }
}

TEST_CASE("a falling strike worm with nothing below goes on falling", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::FALLING);
    field.entity(id).speed_y = Fixed::from_int(1);
    field.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::DOWN); });
    CHECK(field.state_of(id) == State::FALLING);
}

TEST_CASE("a roll falling 8 pixels a frame onto the landscape lands hard with a twang", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).speed_y = Fixed::from_int(8);
    field.entity(id).spin = 4;
    const std::uint32_t seed = field.state.data.random.match_random;
    field.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::DOWN); });
    CHECK(field.state_of(id) == State::LANDED);
    CHECK(field.block(id).hard_landing == 1);
    CHECK(field.block(id).probe_ground == 1);
    CHECK(field.block(id).peak_speed_y == 0x80000);
    // Its dust rate rises by a sixth of its speed, to at most 1.0.
    CHECK(field.block(id).dust_rate == 0x10000);
    CHECK(field.entity(id).speed_y == Fixed());
    CHECK(field.entity(id).spin == 0);
    CHECK(field.strike_worm(id).animation.glyph == 292);
    const auto twang = static_cast<EffectSample>(std::to_underlying(EffectSample::TWANG1) +
                                                 (next_draw(seed, field.state.data.frame.frame) & 0xFF) % 6);
    const auto said = field.voice();
    REQUIRE(said.size() == 1);
    CHECK(said[0].sound == wh::ids::Sound{twang});
}

TEST_CASE("a bump as hard as a hurting fall puffs at its feet", "[strike worm]") {
    for (const std::uint8_t fall_damage : std::initializer_list<std::uint8_t>{0, 18}) {
        Field field;
        field.state.settings.fall_damage = fall_damage;
        const ObjectId id = field.place(20, 10);
        field.entity(id).speed_y = Fixed::from_int(10);
        field.with_delivery(
            [&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::DOWN); });
        CHECK(field.events.told<ImpactPuffed>().size() == (fall_damage == 0 ? 0U : 1U));
    }
}

TEST_CASE("a fast bump says an \"oof\" or an \"ow\" at most every 12 frames, then slides or rolls on",
          "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).speed_x = Fixed::from_raw(0x30001);
    bool counted = false;
    field.with_delivery(
        [&](MatchDelivery& delivery) { counted = confirm_hit(delivery, id, field.landscape, HitSide::NONE); });
    CHECK(counted);
    CHECK(field.block(id).voice_cooldown == 12);
    const auto said = field.voice();
    REQUIRE(said.size() == 1);
    const auto* spoken = std::get_if<SpeechLine>(&said[0].sound);
    REQUIRE(spoken != nullptr);
    CHECK(spoken->line >= SpeechCategory::OOFF1);
    CHECK(std::to_underlying(spoken->line) <= std::to_underlying(SpeechCategory::OOFF1) + 5);
    const std::int32_t after = std::abs(field.entity(id).speed_x.raw());
    CHECK(field.state_of(id) == (after >= 0x50000 ? State::ROLLING : State::SLIDING));
    field.entity(id).speed_x = Fixed::from_raw(0x30001);
    field.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::NONE); });
    CHECK(field.voice().size() == 1);
    // The cooldown runs down a frame at a time.
    field.frame(id);
    CHECK(field.block(id).voice_cooldown == 11);
}

TEST_CASE("a slow bump from below, or into what is not the landscape, neither lands hard nor speaks", "[strike worm]") {
    for (const bool landscape : {true, false}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).speed_y = Fixed::from_int(2);
        const ObjectId other = landscape ? field.landscape : field.add_stone(20, 14);
        CHECK(field.confirm(id, other, HitSide::DOWN));
        CHECK(field.block(id).hard_landing == 0);
        CHECK(field.block(id).peak_speed_y == 0x20000);
        CHECK(field.voice().empty());
    }

    Field nothing;
    const ObjectId id = nothing.place(20, 10);
    nothing.entity(id).speed_y = Fixed::from_int(9);
    CHECK(nothing.confirm(id, NO_OBJECT, HitSide::DOWN));
    CHECK(nothing.block(id).hard_landing == 0);
}

TEST_CASE("a rolling strike worm hit from above weighs its fall and keeps rolling", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).speed_x = Fixed::from_int(1);
    field.entity(id).speed_y = Fixed::from_int(-2);
    CHECK(field.confirm(id, field.landscape, HitSide::UP));
    CHECK(field.block(id).peak_speed_y == 0x20000);
    CHECK(field.state_of(id) == State::ROLLING);
}

TEST_CASE("a dying or drowning strike worm's bump changes nothing of its state", "[strike worm]") {
    for (const State still : {State::DYING, State::DROWNING}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(still);
        field.entity(id).speed_x = Fixed::from_int(6);
        CHECK(field.confirm(id, field.landscape, HitSide::NONE));
        CHECK(field.state_of(id) == still);
        CHECK(field.block(id).peak_speed_x == 0);
    }
}

TEST_CASE("a skimming strike worm slides on a slow bump and rolls on a fast one", "[strike worm]") {
    for (const std::int32_t speed_x : {0x10000, 0x60000}) {
        Field field;
        const ObjectId id = field.place(20, 10);
        field.entity(id).state = std::to_underlying(State::SKIMMING);
        field.entity(id).friction = Fixed::from_int(1);
        field.entity(id).speed_x = Fixed::from_raw(speed_x);
        CHECK(field.confirm(id, field.landscape, HitSide::DOWN));
        const std::int32_t after = std::abs(field.entity(id).speed_x.raw());
        CHECK(field.state_of(id) == (after >= 0x50000 ? State::ROLLING : State::SLIDING));
    }
}

TEST_CASE("a strike worm sliding right turns to face right", "[strike worm]") {
    Field field;
    field.state.data.frame.frame = 100;
    const ObjectId id = field.place(20, 10);
    field.block(id).facing = -1;
    field.entity(id).state = std::to_underlying(State::LANDED);
    field.entity(id).friction = Fixed::from_int(1);
    field.entity(id).speed_x = Fixed::from_int(2);
    field.state.data.frame.frame = 111;
    field.confirm(id, field.landscape, HitSide::UP);
    CHECK(field.block(id).facing == 1);
    CHECK(field.block(id).facing_frame == 111);
}

TEST_CASE("a strike worm turns to face where it slides at most every ten frames", "[strike worm]") {
    Field field;
    field.state.data.frame.frame = 100;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::LANDED);
    // It keeps all its speed across as it hits the floor.
    field.entity(id).friction = Fixed::from_int(1);
    field.entity(id).speed_x = Fixed::from_int(-2);
    field.state.data.frame.frame = 110;
    field.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::UP); });
    CHECK(field.block(id).facing == 1);
    field.entity(id).speed_x = Fixed::from_int(-2);
    field.state.data.frame.frame = 111;
    field.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, field.landscape, HitSide::UP); });
    CHECK(field.block(id).facing == -1);
    CHECK(field.block(id).facing_frame == 111);
}

TEST_CASE("a strike worm skimming off the water flies on and wants the turn's replay", "[strike worm]") {
    for (const std::uint8_t replay_kills : std::initializer_list<std::uint8_t>{0x13, 0x14}) {
        Field field;
        field.state.settings.replay_kills = replay_kills;
        const ObjectId id = field.place(20, 10);
        field.with_delivery([&](MatchDelivery& delivery) { skimmed(delivery, id); });
        CHECK(field.state_of(id) == State::SKIMMING);
        CHECK(field.strike_worm(id).animation.glyph == 149);
        CHECK(field.state.transient.replay_wanted == (replay_kills < 0x14 ? 1U : 0U));
        const auto queued = field.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == wh::ids::Sound{EffectSample::SPLISH});
    }
}

TEST_CASE("a strike worm skimming again stays skimming", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.entity(id).state = std::to_underlying(State::SKIMMING);
    field.show(id, 149, 9);
    field.with_delivery([&](MatchDelivery& delivery) { skimmed(delivery, id); });
    CHECK(field.state_of(id) == State::SKIMMING);
    CHECK(field.strike_worm(id).animation.value == 9);
}

TEST_CASE("a strike worm's drawing leaves it as it was, and other messages reach it as any entity", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.deliver(id, Message{.id = MessageId::RENDER});
    field.deliver(id, Message{.id = MessageId::ANNOUNCE});
    CHECK_FALSE(field.gone(id));
    CHECK(field.state_of(id) == State::ROLLING);
    CHECK(field.entity(id).x == Fixed::from_int(20));
}

TEST_CASE("a team's turn makes a strike worm's handle the newest", "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10);
    field.handle_age(id) = 4;
    field.deliver(id, Message{.id = MessageId::FOCUS_WORMS});
    CHECK(field.handle_age(id) == 0u);
}

TEST_CASE("a strike worm's stream record is its tag 19, 0x54 bytes and its animation, which WA.exe cannot read",
          "[strike worm]") {
    Field field;
    const ObjectId id = field.place(20, 10, 2);
    field.block(id).dust = 0x1234;
    const StateImage image = write_state(field.state);
    const auto read = read_state(image, field.state.settings);
    REQUIRE_FALSE(read.has_value());
    CHECK(read.error().error == StateError::UNSUPPORTED_KIND);
    CHECK(read.error().kind_tag == KindTag::STRIKE_WORM);
}
