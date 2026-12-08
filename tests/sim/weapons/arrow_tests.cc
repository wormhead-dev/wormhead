// SPDX-License-Identifier: GPL-3.0-or-later
// The Longbow's arrows (weapons/arrow.cc): the shot, the constructor and
// its start, the frame with its flight and landing, the strike and what it runs into.
#include <effects/effects.hh>
#include <weapons/arrow.hh>
#include <world/collision.hh>
#include <world/entities.hh>

#include <wh/math/angle.hh>
#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string_view>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

constexpr std::uint32_t RESTING_SHAPE = 6;
constexpr std::uint32_t FLYING_SHAPE = 7;
constexpr std::uint32_t FIRST_HEADING_SHAPE = 10;

// Team 1's worms 1 (the archer) and 2, and team 2's worm, on the 64 pixel
// square test map; the arrow's resting shape is empty, as masks.img's
// (0, 0) is, its flying shape one pixel, the shapes it tests where it points
// the pixel to its right, its pictures three pixels square, and two entity
// handles are free.
struct Range : TestWorld {
    explicit Range(bool with_launcher = true) : TestWorld({2, 1}) {
        state.settings.logic_version = 500;
        state.setup.map_width = 64;
        state.setup.side_limit = 1000;
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slot_count = 2;
        state.setup.shapes[RESTING_SHAPE] = CollisionShape{.mask = testing::empty_mask(1, 1)};
        state.setup.shapes[FLYING_SHAPE] = testing::solid_shape(1, 1);

        for (std::size_t sector = 0; sector < ARROW_IMAGE_COUNT; ++sector) {
            CollisionShape ahead = testing::solid_shape(1, 1);
            ahead.hot_x = -1;
            state.setup.shapes[FIRST_HEADING_SHAPE + sector] = ahead;
            state.setup.arrow_images[sector] = testing::solid_shape(3, 3).mask;
        }

        if (with_launcher) {
            EventListener listener{};
            listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
            launcher = state.objects.add(root, listener);
        }
    }

    ObjectId launcher = NO_OBJECT;

    // The archer shoots from pixel (x, y) at (dx, dy) pixels a frame; the
    // arrow, or no_object when there is none.
    ObjectId shoot(std::int32_t x, std::int32_t y, std::int32_t dx, std::int32_t dy, std::int32_t team = 1,
                   std::int32_t worm = 1) {
        WeaponDef longbow{};
        longbow.aim_style = AimStyle::AIMED;
        longbow.options = std::to_underlying(FiringMode::FIXED_SPEED);
        longbow.parameter = 15;
        LaunchParams launch{};
        launch.team = team;
        launch.worm = worm;
        launch.x = px(x);
        launch.y = px(y);
        launch.speed_x = px(dx);
        launch.speed_y = px(dy);
        const std::size_t before = state.objects.size();
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { shoot_arrow(delivery, longbow, launch); });
        return state.objects.size() == before ? NO_OBJECT : std::prev(state.objects.end())->id;
    }

    Arrow& arrow(ObjectId id) { return state.objects.get<Arrow>(id); }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }

    // A gravestone held back from settling, so that a push, which lifts
    // the hold, shows.
    void hold(ObjectId stone) { state.objects.get<Gravestone>(stone).entity.block.settle_hold = -1; }

    [[nodiscard]] bool pushed(ObjectId stone) {
        return state.objects.get<Gravestone>(stone).entity.block.settle_hold == 0;
    }

    [[nodiscard]] bool landed(std::int32_t x, std::int32_t y) const {
        const CollisionMask& mask = state.landscape.mask;
        const std::size_t at = static_cast<std::size_t>(y) * mask.stride + static_cast<std::size_t>(x / 8);
        return ((mask.rows[at] >> (x % 8)) & 1U) != 0;
    }
};

std::int32_t heading_of(std::int32_t dx, std::int32_t dy) { return wh::math::atan2(px(dx), px(-dy)).units; }

// The sounds the range queued of `sample`.
std::vector<SoundQueued> queued(const Range& range, wh::ids::EffectSample sample) {
    std::vector<SoundQueued> found;
    std::ranges::copy_if(range.events.told<SoundQueued>(), std::back_inserter(found),
                         [&](const SoundQueued& sound) { return sound.sound == wh::ids::Sound{sample}; });
    return found;
}

}  // namespace

TEST_CASE("the Longbow's arrow joins the world under the launcher, without wind or gravity", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 2, -1);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.state.world.layers[std::to_underlying(Layer::ARROWS)].index_of(id) == 0u);
    const Arrow& arrow = range.arrow(id);
    CHECK(arrow.block.handle_slot == 10);
    CHECK(arrow.block.launch.team == 1);
    CHECK(arrow.block.damage == 15);
    CHECK(arrow.block.heading == heading_of(2, -1));
    CHECK(range.state.transient.weapon_load == 2);
    const EntityBlock& entity = arrow.entity.block;
    CHECK(entity.x == px(20));
    CHECK(entity.speed_x == px(2));
    CHECK(entity.shape == FLYING_SHAPE);
    CHECK(entity.collides_with == ~layer_bit(Layer::GRAVESTONES));
    CHECK(entity.gravity_scale.raw() == 0);
    CHECK(entity.wind_scale.raw() == 0);
    CHECK(entity.targetable == 1);
    CHECK(owner_team(range.state, id) == 1);
    // Below logic version -1 it collides with the gravestones too.
    Range old;
    old.state.settings.logic_version = -2;
    CHECK(old.arrow(old.shoot(20, 20, 2, 0)).entity.block.collides_with == ~0U);
}

TEST_CASE("an arrow is not shot when the weapons flying weigh too much, or without its launcher", "[arrow]") {
    for (const std::int32_t version : {59, 60}) {
        CAPTURE(version);
        Range range;
        range.state.settings.logic_version = version;
        range.state.transient.weapon_load = 699;
        CHECK(range.shoot(20, 20, 2, 0) == NO_OBJECT);
        CHECK(range.state.data.random.game_state == (version < 60 ? GameState::FAULT : GameState::PLAYING));
    }

    Range bare(false);
    bare.shoot(20, 20, 2, 0);
    CHECK(bare.noted("an arrow without its launcher"));
}

TEST_CASE("an arrow shot inside the landscape strikes its archer and is gone", "[arrow]") {
    Range range;
    range.solid(21, 20, 22, 21);
    const ObjectId id = range.shoot(20, 20, 8, 4);
    REQUIRE(id != NO_OBJECT);
    CHECK(range.gone(id));
    CHECK(range.state.transient.weapon_load == 0);
    // Turned back, a quarter of its speed.
    CHECK(range.worm(1, 1).entity.block.speed_x == px(-2));
    CHECK(range.worm(1, 1).entity.block.speed_y == px(-1));
    // An archer who is gone leaves the strike unported.
    Range lone;
    lone.solid(21, 20, 22, 21);
    lone.worm(1, 1).keys.first = 0;
    lone.shoot(20, 20, 8, 4);
    CHECK(lone.noted("an arrow striking an archer who is gone"));
}

TEST_CASE("an arrow shot into another entity strikes it there; one whose shape does not fit is gone", "[arrow]") {
    Range range;
    const ObjectId stone = range.add_stone(21, 20, layer_bit(Layer::LANDSCAPE), Layer::MINES);
    range.hold(stone);
    const ObjectId id = range.shoot(20, 20, 8, 0, 2);
    CHECK(range.gone(id));
    // The gravestone takes a push.
    CHECK(range.pushed(stone));

    // From logic version 20 the gravestones are passed by.
    for (const std::int32_t version : {20, 19}) {
        CAPTURE(version);
        Range graveyard;
        graveyard.state.settings.logic_version = version;
        graveyard.add_stone(21, 20);
        CHECK(graveyard.gone(graveyard.shoot(20, 20, 8, 0)) == (version < 20));
    }

    Range blocked;
    blocked.state.setup.shapes[FLYING_SHAPE] = testing::solid_shape(3, 3);
    blocked.solid(22, 22, 23, 23);
    CHECK(blocked.gone(blocked.shoot(20, 20, 8, 0)));
}

TEST_CASE("an arrow flies where it points and takes its flying shape", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    Arrow& arrow = range.arrow(id);
    arrow.entity.block.speed_x = px(-3);
    arrow.entity.block.speed_y = px(1);
    arrow.entity.block.shape = RESTING_SHAPE;
    range.frame(id);
    REQUIRE_FALSE(range.gone(id));
    CHECK(arrow.block.heading == heading_of(-3, 1));
    CHECK(arrow.entity.block.shape == FLYING_SHAPE);
    CHECK(range.state.data.frame.physics_countdown == 12);
    // Falling straight down it points down.
    arrow.entity.block.speed_x = {};
    range.frame(id);
    CHECK(arrow.block.heading == heading_of(0, 1));
    // A still arrow keeps where it pointed.
    arrow.entity.block.speed_y = {};
    range.frame(id);
    CHECK(arrow.block.heading == heading_of(0, 1));
}

TEST_CASE("an arrow off the map's sides, or high above it from logic version 71, falls twice as hard", "[arrow]") {
    struct Case {
        std::int32_t x;
        std::int32_t y;
        std::int32_t speed_x;
        std::int32_t version;
        bool falls;
    };

    for (const Case& test : {Case{-65, 20, 1, 500, true}, Case{-64, 20, 1, 500, false}, Case{129, 20, 1, 500, true},
                             Case{128, 20, 1, 500, false}, Case{20, -2049, 0, 71, true}, Case{20, -2049, 0, 70, false},
                             Case{20, -2049, 1, 71, false}, Case{20, -2048, 0, 71, false}}) {
        CAPTURE(test.x, test.y, test.speed_x, test.version);
        Range range;
        range.state.settings.logic_version = test.version;
        const ObjectId id = range.shoot(20, 20, 0, 0);
        Arrow& arrow = range.arrow(id);
        arrow.entity.block.x = px(test.x);
        arrow.entity.block.y = px(test.y);
        arrow.entity.block.speed_x = Fixed::from_raw(test.speed_x);
        range.frame(id);
        CHECK(arrow.block.falling == (test.falls ? 1 : 0));
        CHECK(arrow.entity.block.gravity_scale.raw() == (test.falls ? 0x20000 : 0));
        // Once falling it stays so.
        arrow.entity.block.gravity_scale = {};
        range.frame(id);
        CHECK(arrow.entity.block.gravity_scale.raw() == 0);
    }
}

TEST_CASE("an arrow too far from the map's middle is done at the end of its frame", "[arrow]") {
    for (const std::int32_t x : {82, 81}) {
        CAPTURE(x);
        Range range;
        range.state.setup.side_limit = 50;
        const ObjectId id = range.shoot(20, 20, 0, 0);
        range.arrow(id).entity.block.x = px(x);
        range.frame(id);
        CHECK(range.gone(id) == (x == 82));
    }
}

TEST_CASE("an arrow below the map's bottom is gone", "[arrow]") {
    for (const std::int32_t y : {1000, 999}) {
        CAPTURE(y);
        Range range;
        const ObjectId id = range.shoot(20, 20, 0, 0);
        range.arrow(id).entity.block.y = px(y);
        range.frame(id);
        CHECK(range.gone(id) == (y == 1000));
    }
}

TEST_CASE("an arrow in the water bubbles, and once drowned collides with the water alone", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    Arrow& arrow = range.arrow(id);
    arrow.entity.block.y = px(900);
    const std::uint32_t before = range.state.data.random.secondary_random;

    for (int frame = 0; frame < 3; ++frame) {
        range.frame(id);
    }

    CHECK(range.state.data.random.secondary_random == before);
    CHECK(range.events.told<BubbleReleased>().empty());
    range.frame(id);
    CHECK(range.state.data.random.secondary_random != before);
    CHECK(arrow.block.bubble_phase == 0);
    CHECK(range.events.told<BubbleReleased>() ==
          std::vector{BubbleReleased{.x = arrow.entity.block.x,
                                     .y = arrow.entity.block.y,
                                     .sizing = BubbleSizing::HIGH_THIRD,
                                     .water_line = range.state.data.frame.water_level,
                                     .secondary_random = before}});
    // Floating or drowned, above the water too.
    arrow.entity.block.y = px(20);
    arrow.entity.block.halve_impulse = 1;
    range.frame(id);
    CHECK(arrow.block.bubble_phase == 0x4000);
    CHECK(arrow.block.was_floating == 1);
    arrow.entity.block.halve_impulse = 0;
    arrow.entity.block.drowned = 1;
    range.frame(id);
    CHECK(arrow.block.bubble_phase == 0x8000);
    CHECK(arrow.block.was_floating == 0);
    CHECK(arrow.block.sunk == 1);
    CHECK(arrow.entity.block.collides_with == layer_bit(Layer::WATER));
    // Sunk, it no longer looks where it points, and lasts.
    range.solid(20, 20, 21, 21);
    range.frame(id);
    CHECK_FALSE(range.gone(id));
    // Once done, it goes.
    arrow.entity.block.state = 1;
    range.frame(id);
    CHECK(range.gone(id));
}

TEST_CASE("an arrow that points into the landscape sticks: its picture lands there", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    Arrow& arrow = range.arrow(id);
    arrow.entity.block.speed_x = px(4);
    range.solid(21, 20, 22, 21);
    range.frame(id);
    CHECK(range.gone(id));
    // Its picture, three pixels square, centred on the arrow.
    CHECK(range.landed(19, 19));
    CHECK(range.landed(21, 21));
    CHECK_FALSE(range.landed(22, 21));
    // A frontend hears the picture landed: the arrow pointing right.
    REQUIRE(range.events.told<LandImaged>().size() == 1);
    CHECK(range.events.told<LandImaged>()[0].kind == LandImageKind::ARROW);
    CHECK(range.events.told<LandImaged>()[0].index == 8);
    CHECK(range.events.told<LandImaged>()[0].x == 20);
}

TEST_CASE("a sticking arrow strikes what lies where it points instead", "[arrow]") {
    for (const std::int32_t version : {7, 6}) {
        CAPTURE(version);
        Range range;
        range.state.settings.logic_version = version;
        const ObjectId id = range.shoot(20, 20, 0, 0);
        Arrow& arrow = range.arrow(id);
        arrow.entity.block.speed_x = px(4);
        arrow.block.sticking = 1;
        arrow.entity.block.state = 1;
        const ObjectId stone = range.add_stone(21, 20);
        range.hold(stone);
        range.frame(id);
        CHECK(range.gone(id));
        // From logic version 7 the gravestones are not looked at.
        CHECK(range.landed(20, 20) == (version >= 7));
        CHECK(range.pushed(stone) == (version < 7));
    }
}

TEST_CASE("a sticking arrow without its picture lands nothing", "[arrow]") {
    Range range;
    range.state.setup.arrow_images = ImageMasks(ARROW_IMAGE_COUNT);
    const ObjectId id = range.shoot(20, 20, 0, 0);
    range.arrow(id).entity.block.speed_x = px(4);
    range.solid(21, 20, 22, 21);
    range.frame(id);
    CHECK(range.noted("an aim-arrow picture the game data did not give"));
}

TEST_CASE("an arrow that points into a worm strikes it, a quarter of its speed", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0, 0);
    range.arrow(id).entity.block.speed_x = px(8);
    range.arrow(id).entity.block.speed_y = px(-4);
    range.place_worm(2, 1, 21, 20);
    range.frame(id);
    CHECK(range.gone(id));
    CHECK(range.worm(2, 1).entity.block.speed_x == px(2));
    CHECK(range.worm(2, 1).entity.block.speed_y == px(-1));
}

TEST_CASE("an arrow that strikes something thuds where it is, at priority 5", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0, 0);
    range.arrow(id).entity.block.speed_x = px(8);
    range.place_worm(2, 1, 21, 20);
    range.frame(id);
    const std::vector<SoundQueued> thuds = queued(range, wh::ids::EffectSample::LONGBOW_IMPACT);
    REQUIRE(thuds.size() == 1);
    CHECK(thuds[0].priority == 5);
    CHECK(thuds[0].volume == px(1));
    CHECK(thuds[0].pitch == px(1));
    CHECK(thuds[0].source.from == Heard::OBJECT);
    CHECK(thuds[0].source.object == id);
}

TEST_CASE("an arrow's first frame afloat splashes when it comes down faster than a pixel a frame", "[arrow]") {
    const auto splashes = [](std::int32_t speed_y, std::int32_t was_floating) {
        Range range;
        const ObjectId id = range.shoot(20, 20, 0, 0);
        Arrow& arrow = range.arrow(id);
        arrow.entity.block.speed_y = Fixed::from_raw(speed_y);
        arrow.entity.block.halve_impulse = 1;
        arrow.block.was_floating = was_floating;
        range.frame(id);
        CHECK(arrow.block.was_floating == 1);
        const std::vector<SoundQueued> found = queued(range, wh::ids::EffectSample::SPLASH);
        for (const SoundQueued& sound : found) {
            CHECK(sound.priority == 5);
            CHECK(sound.volume == px(1));
        }

        return found.size();
    };
    CHECK(splashes(0x10001, 0) == 1);
    CHECK(splashes(-0x10001, 0) == 1);
    CHECK(splashes(0x10000, 0) == 0);
    // Afloat already, it is quiet.
    CHECK(splashes(0x20000, 1) == 0);
}

TEST_CASE("an arrow into the water splashes a twentieth as loud as any entity, at priority 0", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    Arrow& arrow = range.arrow(id);
    arrow.entity.block.speed_x = Fixed::from_raw(-0x30000);
    arrow.entity.block.speed_y = Fixed::from_raw(0x1FFFB);
    range.call(id, [&](auto&, MatchDelivery& delivery) { floating_changed(delivery, id); });
    const std::vector<SoundQueued> found = queued(range, wh::ids::EffectSample::SPLASH);
    REQUIRE(found.size() == 1);
    CHECK(found[0].priority == 0);
    // (0x30000 + 0x1FFFB) / 5 + 0x8000 = 0x17FFF, then / 20.
    CHECK(found[0].volume.raw() == 0x17FFF / 20);
    CHECK(found[0].pitch == px(1));
}

TEST_CASE("below logic version -1 an arrow looks for gravestones too before the landscape", "[arrow]") {
    Range range;
    range.state.settings.logic_version = -2;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    range.arrow(id).entity.block.speed_x = px(4);
    range.solid(21, 20, 22, 21);
    range.frame(id);
    CHECK(range.gone(id));
}

TEST_CASE("an arrow the physics runs into something strikes it and is done", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0, 2);
    range.arrow(id).entity.block.speed_x = px(-4);
    const ObjectId stone = range.add_stone(30, 30);
    range.hold(stone);
    range.call(id, [&](auto&, MatchDelivery& delivery) { CHECK(confirm_hit(delivery, id, stone, HitSide::RIGHT)); });
    const Arrow& arrow = range.arrow(id);
    CHECK(arrow.entity.block.state == 1);
    CHECK(arrow.entity.block.settle_hold == 1);
    CHECK(range.pushed(stone));
}

TEST_CASE("an arrow takes no message but its frame", "[arrow]") {
    Range range;
    const ObjectId id = range.shoot(20, 20, 0, 0);
    const Payload words =
        encode(Push{.kind = PushKind::ARROW, .x = {}, .y = {}, .dx = 0x10000, .dy = 0, .damage = 0, .team = 0});
    range.deliver(id, Message{.id = MessageId::PUSH, .payload = words, .size = PAYLOAD_SIZE});
    CHECK(range.arrow(id).entity.block.speed_x.raw() == 0);
}

TEST_CASE("chips fly where a landscape pixel lies along each try", "[arrow]") {
    Range range;
    range.solid(18, 18, 23, 23);
    const std::uint32_t before = range.state.data.random.match_random;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 3276, 1); });
    CHECK(range.state.data.random.match_random != before);
    const std::uint32_t after = range.state.data.random.match_random;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(40), px(40), 0, 3276, 1); });
    CHECK(range.state.data.random.match_random == after);
}

TEST_CASE("each chip is told with its try's draws and the pixel it found", "[arrow]") {
    Range range;
    // Only the try straight up from (20, 20) finds land, at (20, 18).
    range.solid(20, 18, 21, 19);
    const std::uint32_t before = range.state.data.random.match_random;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 0, 2); });
    const auto chips = range.events.told<ChipThrown>();
    REQUIRE(chips.size() == 6);
    wh::math::MatchRandom random(before);
    const std::uint32_t frame = range.state.data.frame.frame;

    for (const ChipThrown& chip : chips) {
        CHECK(chip == ChipThrown{.x = px(20),
                                 .y = px(20),
                                 .direction = 0,
                                 .first_draw = random.next(frame),
                                 .second_draw = random.next(frame),
                                 .pixel_x = 20,
                                 .pixel_y = 18});
    }
}

TEST_CASE("under the pixel bug chips fly only from pixels solid when the landscape was built", "[arrow]") {
    Range range;
    range.state.settings.pixel_bug = true;
    range.state.landscape.built_mask = range.state.landscape.mask;
    range.solid(18, 18, 23, 23);
    const std::uint32_t before = range.state.data.random.match_random;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 3276, 1); });
    CHECK(range.state.data.random.match_random == before);
    range.state.landscape.built_mask = range.state.landscape.mask;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 3276, 1); });
    CHECK(range.state.data.random.match_random != before);
    CHECK(range.state.unported.parts.empty());
}

TEST_CASE("under the pixel bug a match without its landscape as built is a stop", "[arrow]") {
    Range range;
    range.state.settings.pixel_bug = true;
    range.solid(18, 18, 23, 23);
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 3276, 1); });
    CHECK(range.noted("the pixel bug's landscape as it was built, which this match lacks"));
    range.state.unported.parts.clear();
    range.state.landscape.built_mask = range.state.landscape.mask;
    range.state.landscape.built_mask.height = 1;
    range.with_delivery([&](MatchDelivery& delivery) { throw_chips(delivery, px(20), px(20), 0, 3276, 1); });
    CHECK_FALSE(range.state.unported.parts.empty());
}

TEST_CASE("a shape probe finds any targetable entity of its layers, the asker too", "[arrow]") {
    Range range;
    const ObjectId stone = range.add_stone(20, 20);
    const std::uint32_t stones = layer_bit(Layer::GRAVESTONES);
    CHECK(probe_shape(range.state, testing::PIXEL_SHAPE, px(20), px(20), stones) == stone);
    CHECK(probe_shape(range.state, testing::PIXEL_SHAPE, px(21), px(20), stones) == NO_OBJECT);
    CHECK(probe_shape(range.state, testing::PIXEL_SHAPE, px(20), px(20), layer_bit(Layer::ARROWS)) == NO_OBJECT);
    range.entity(stone).targetable = 0;
    CHECK(probe_shape(range.state, testing::PIXEL_SHAPE, px(20), px(20), stones) == NO_OBJECT);
    // A list's emptied slots are passed by.
    range.solid(41, 40, 42, 41);
    CHECK(range.gone(range.shoot(40, 40, 0, 0)));
    CHECK(probe_shape(range.state, testing::PIXEL_SHAPE, px(40), px(40), layer_bit(Layer::ARROWS)) == NO_OBJECT);
}

TEST_CASE("an arrow of a team but no worm has no archer to strike back", "[arrow]") {
    // No worm to look up: the strike is never turned back.
    Range range;
    const ObjectId stone = range.add_stone(21, 20, layer_bit(Layer::LANDSCAPE), Layer::MINES);
    range.hold(stone);
    CHECK(range.gone(range.shoot(20, 20, 8, 0, 1, 0)));
    CHECK(range.pushed(stone));
}
