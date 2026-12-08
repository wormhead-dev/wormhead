// SPDX-License-Identifier: GPL-3.0-or-later
// An entity on a line (world/line.cc): the line's layout, its hold, the walk
// of its free part, the hold taken and before logic version 35, a new length
// and the physics' step on it.
#include <world/entities.hh>
#include <world/line.hh>
#include <world/physics.hh>

#include <wh/math/angle.hh>
#include <wh/math/distance.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;
using wh::sim::testing::px;

namespace {

constexpr std::int32_t DOWN = 0x8000;  // a line hanging straight down

std::int32_t sine_of(std::int32_t angle) {
    return wh::math::sine(wh::math::Angle{static_cast<std::uint16_t>(angle)}).raw();
}

std::int32_t cosine_of(std::int32_t angle) {
    return wh::math::cosine(wh::math::Angle{static_cast<std::uint16_t>(angle)}).raw();
}

// A one-pixel stone hanging `length` pixels below a solid pixel at (32, 10),
// with no air resistance.
struct Hanging {
    TestWorld world;
    ObjectId stone = NO_OBJECT;

    explicit Hanging(std::int32_t length = 20, std::int32_t version = 400) {
        world.state.settings.logic_version = version;
        world.solid(32, 10, 33, 11);
        stone = world.add_stone(32, 10 + length);
        EntityBase& base = entity();
        base.block.air_resistance = Fixed::from_int(1);
        REQUIRE(attach_line(world.state, base, px(32).raw(), px(10).raw(), px(length).raw(), DOWN));
    }

    EntityBase& entity() { return *entity_of(world.state, stone); }

    EntityBlock& block() { return entity().block; }

    void swing() {
        world.with_delivery([&](MatchDelivery& delivery) { swing_on_line(delivery, stone); });
    }

    ObjectId walk(std::int32_t& time_left, std::int32_t* part = nullptr) {
        const LinePlan plan = plan_line(entity());
        return walk_line(world.state, stone, entity(), plan, time_left, part);
    }
};

}  // namespace

TEST_CASE("the line's layout: 8-pixel segments turned by their steps, the free part after the last wrap", "[line]") {
    Hanging line;
    const LinePlan plan = plan_line(line.entity());
    REQUIRE(line.block().arc_steps == 3);

    for (std::int32_t index = 0; index < 3; ++index) {
        const LineSegment& segment = plan.segments[static_cast<std::size_t>(index)];
        CAPTURE(index);
        CHECK(segment.x == px(32).raw());
        CHECK(segment.y == px(10 + 8 * index).raw());
        CHECK(segment.heading == DOWN);
        CHECK(segment.end_y == px(18 + 8 * index).raw());
        CHECK(segment.neg_cosine == px(1).raw());
    }

    CHECK(plan.heading == DOWN);
    // No wraps: the whole line swings.
    CHECK(plan.free_index == 0);
    CHECK(plan.free_length == px(20).raw());

    line.entity().arc[0].flag = 1;
    const LinePlan wrapped = plan_line(line.entity());
    CHECK(wrapped.free_index == 1);
    CHECK(wrapped.free_length == px(12).raw());
}

TEST_CASE("the landscape is solid only inside its mask; a ray stops at its first solid step", "[line]") {
    TestWorld world;
    world.solid(5, 7, 6, 8);
    CHECK(landscape_solid(world.state, 5, 7));
    CHECK_FALSE(landscape_solid(world.state, 6, 7));

    for (const auto& [x, y] : {std::pair{-1, 7}, std::pair{64, 7}, std::pair{5, -1}, std::pair{5, 64}}) {
        CHECK_FALSE(landscape_solid(world.state, x, y));
    }

    CHECK(cast_ray(world.state, px(5).raw(), px(0).raw(), 0, px(1).raw(), 10) == 7);
    CHECK(cast_ray(world.state, px(5).raw(), px(0).raw(), 0, px(1).raw(), 6) == -1);
    CHECK(cast_ray(world.state, px(5).raw(), px(7).raw(), 0, px(1).raw(), -1) == -1);
}

TEST_CASE("taking hold: the line's steps, its turn and the entity's angle; too long a line takes none", "[line]") {
    for (const std::int32_t version : {41, 40}) {
        CAPTURE(version);
        TestWorld world;
        world.state.settings.logic_version = version;
        EntityBase& entity = *entity_of(world.state, world.add_stone(10, 10));
        entity.block.resting = 2;
        REQUIRE(attach_line(world.state, entity, px(3).raw(), px(4).raw(), px(30).raw(), 0x2000));
        CHECK(entity.block.arc_a == px(3));
        CHECK(entity.block.arc_b == px(4));
        CHECK(entity.block.arc_phase == px(30).raw());
        CHECK(entity.block.arc_steps == 4);
        REQUIRE(entity.arc.size() == 4u);
        CHECK(entity.arc[0].angle_change == 0x2000);
        CHECK(entity.arc[3].angle_change == 0);
        CHECK(entity.block.angle == 0xA000u);
        CHECK(entity.block.projectile_physics == 1);
        CHECK(entity.block.resting == (version >= 41 ? 0 : 2));
    }

    TestWorld world;
    EntityBase& entity = *entity_of(world.state, world.add_stone(10, 10));
    CHECK_FALSE(attach_line(world.state, entity, 0, 0, px(512).raw(), 0));
    CHECK(entity.block.arc_steps == 65);
    CHECK(entity.block.projectile_physics == 0);
    CHECK_FALSE(attach_line(world.state, entity, 0, 0, px(-9).raw(), 0));
    CHECK(noted(world.state, "a line of no steps"));
}

TEST_CASE("a new length moves the entity along the line and scales its speed", "[line]") {
    Hanging longer;
    longer.block().speed_x = px(2);
    REQUIRE(set_line_length(longer.world.state, longer.stone, px(28).raw()));
    CHECK(longer.block().y == px(38));
    CHECK(longer.block().arc_steps == 4);
    CHECK(longer.entity().arc.size() == 4u);
    CHECK(longer.block().arc_phase == px(28).raw());
    // 20 / 28 of the speed.
    CHECK(longer.block().speed_x.raw() == (px(2) * Fixed::from_raw(0x10000 * 20 / 28)).raw());

    Hanging shorter;
    REQUIRE(set_line_length(shorter.world.state, shorter.stone, px(12).raw()));
    CHECK(shorter.block().y == px(22));
    CHECK(shorter.block().arc_steps == 2);
    CHECK(shorter.entity().arc.size() == 2u);

    // One segment, lengthened: it goes on along its only segment.
    Hanging single(7);
    REQUIRE(single.block().arc_steps == 1);
    REQUIRE(set_line_length(single.world.state, single.stone, px(15).raw()));
    CHECK(single.block().y == px(25));
    CHECK(single.entity().arc.size() == 2u);
}

TEST_CASE("no new length off a line, below 10 pixels, past 64 steps or where the entity does not fit", "[line]") {
    TestWorld off;
    const ObjectId loose = off.add_stone(10, 10);
    CHECK_FALSE(set_line_length(off.state, loose, px(20).raw()));

    Hanging line;
    CHECK_FALSE(set_line_length(line.world.state, line.stone, px(9).raw()));
    CHECK_FALSE(set_line_length(line.world.state, line.stone, px(512).raw()));
    line.world.solid(32, 34, 33, 35);
    CHECK_FALSE(set_line_length(line.world.state, line.stone, px(24).raw()));
    CHECK(line.block().y == px(30));
    CHECK(line.block().arc_phase == px(20).raw());
}

TEST_CASE("the hold is lost when the anchor or the landscape past a wrap is no longer solid", "[line]") {
    Hanging line;
    CHECK_FALSE(lost_hold(line.world.state, line.stone, line.entity(), plan_line(line.entity())));
    // Before rules 107 nothing is asked.
    line.world.state.landscape.mask = testing::empty_mask(64, 64);
    CHECK(lost_hold(line.world.state, line.stone, line.entity(), plan_line(line.entity())));
    line.world.state.settings.logic_version = 106;
    CHECK_FALSE(lost_hold(line.world.state, line.stone, line.entity(), plan_line(line.entity())));

    // A wrap at the second segment: solid just past it, along its heading.
    Hanging wrapped;
    wrapped.entity().arc[1].flag = 0x10000;
    const LinePlan plan = plan_line(wrapped.entity());
    CHECK(lost_hold(wrapped.world.state, wrapped.stone, wrapped.entity(), plan));
    wrapped.world.solid(32, 26, 33, 27);
    CHECK_FALSE(lost_hold(wrapped.world.state, wrapped.stone, wrapped.entity(), plan));
    // The first segment's wrap is asked about from rules 114 only.
    Hanging first(20, 113);
    first.entity().arc[0].flag = 0x10000;
    CHECK_FALSE(lost_hold(first.world.state, first.stone, first.entity(), plan_line(first.entity())));
    first.world.state.settings.logic_version = 114;
    CHECK(lost_hold(first.world.state, first.stone, first.entity(), plan_line(first.entity())));
}

TEST_CASE("from rules 114 a worm on the bungee is not asked about its anchor", "[line]") {
    for (const std::int32_t version : {113, 114}) {
        CAPTURE(version);
        TestWorld world;
        world.state.settings.logic_version = version;
        EntityBlock& block = world.place_worm(1, 1, 32, 30);
        block.state = std::to_underlying(WormState::BUNGEE);
        EntityBase& worm = *entity_of(world.state, world.worm_id(1, 1));
        REQUIRE(attach_line(world.state, worm, px(32).raw(), px(10).raw(), px(20).raw(), DOWN));
        CHECK(lost_hold(world.state, world.worm_id(1, 1), worm, plan_line(worm)) == (version < 114));
        // A worm on the rope is asked.
        block.state = std::to_underlying(WormState::NINJA_ROPE);
        CHECK(lost_hold(world.state, world.worm_id(1, 1), worm, plan_line(worm)));
    }
}

TEST_CASE("a walk swings the entity about the free part's start at its speed across the line", "[line]") {
    Hanging line;
    line.block().speed_x = px(2);
    std::int32_t time_left = 0x10000;
    CHECK(line.walk(time_left) == NO_OBJECT);
    CHECK(time_left == 0);
    const std::int32_t heading = line.entity().arc[0].angle_change;
    // Three steps of a turn of swing / (2 pi * 20 px), toward the speed.
    const auto turn = static_cast<std::int32_t>((static_cast<std::int64_t>(px(-2).raw()) * 0x10000) /
                                                (Fixed::from_raw(0x6487E) * px(20)).raw());
    CHECK(heading == DOWN + (Fixed::from_raw(turn) * Fixed::from_raw(0x10000)).raw());
    CHECK(line.block().x == px(32) + Fixed::from_raw((Fixed::from_raw(sine_of(heading)) * px(20)).raw()));
    CHECK(line.block().y == px(10) - (Fixed::from_raw(cosine_of(heading)) * px(20)));
    CHECK(line.block().speed_x == px(-2) * Fixed::from_raw(cosine_of(heading)));
    CHECK(line.block().speed_y == px(-2) * Fixed::from_raw(sine_of(heading)));
}

TEST_CASE("a walk ends at once on a line of a pixel or without a swing", "[line]") {
    Hanging short_line(1);
    std::int32_t time_left = 0x10000;
    short_line.block().speed_x = px(1);
    CHECK(short_line.walk(time_left) == NO_OBJECT);
    CHECK(time_left == 0);
    CHECK(short_line.block().speed_x == px(1));

    Hanging still;
    still.block().speed_y = px(3);  // along the line: no swing across it
    time_left = 0x10000;
    CHECK(still.walk(time_left) == NO_OBJECT);
    CHECK(time_left == 0);
    CHECK(still.block().speed_y == Fixed{});
}

TEST_CASE("the scheme's rope speed limit, the turn's limit and a swing too fast to step", "[line]") {
    for (const std::int32_t speed : {4, -4}) {
        CAPTURE(speed);
        Hanging limited;
        limited.world.state.settings.max_rope_speed = px(1).raw();
        limited.block().speed_x = px(speed);
        std::int32_t time_left = 0x10000;
        static_cast<void>(limited.walk(time_left));
        // Two steps at most: the clamped swing of one pixel.
        CHECK(limited.block().speed_x.raw() == (Fixed::from_raw(speed > 0 ? -0x10000 : 0x10000) *
                                                Fixed::from_raw(cosine_of(limited.entity().arc[0].angle_change)))
                                                   .raw());
    }

    for (const std::int32_t speed : {30, -30}) {
        CAPTURE(speed);
        Hanging fast(10);
        fast.block().speed_x = px(speed);
        std::int32_t time_left = 0x10000;
        static_cast<void>(fast.walk(time_left));
        // At most a tenth of a turn a frame.
        CHECK(fast.entity().arc[0].angle_change == DOWN + (speed > 0 ? -0x1999 : 0x1999));
    }

    // Within the limit, the swing is its own.
    Hanging free_swing;
    free_swing.block().speed_x = px(2);
    Hanging within;
    within.world.state.settings.max_rope_speed = px(4).raw();
    within.block().speed_x = px(2);
    std::int32_t free_time = 0x10000;
    std::int32_t within_time = 0x10000;
    static_cast<void>(free_swing.walk(free_time));
    static_cast<void>(within.walk(within_time));
    CHECK(within.block().speed_x == free_swing.block().speed_x);

    Hanging wild;
    wild.block().speed_x = Fixed::from_raw(INT32_MIN);
    std::int32_t time_left = 0x10000;
    CHECK(wild.walk(time_left) == NO_OBJECT);
    CHECK(time_left == 0);
    CHECK(wild.entity().arc[0].angle_change == DOWN);
}

TEST_CASE("the line wraps where its free part meets the landscape", "[line]") {
    for (const std::int32_t version : {400, 200, 167, 106}) {
        CAPTURE(version);
        Hanging line(20, version);
        line.block().speed_x = px(2);
        // Solid beside the line's middle, where its first segment's end
        // swings to.
        line.world.solid(32, 17, 40, 19);
        std::int32_t time_left = 0x10000;
        CHECK(line.walk(time_left) == NO_OBJECT);
        const std::int32_t flag = line.entity().arc[0].flag;

        if (version < 107) {
            CHECK(flag == -1);
        } else {
            CHECK(flag != 0);
        }

        // The step's time was not walked.
        CHECK(time_left == 0x10000);
        CHECK(line.block().y == px(30));
    }
}

TEST_CASE("past an earlier wrap, the new wrap's flag is its turn from the free part's start", "[line]") {
    Hanging line(30);
    line.entity().arc[0].flag = -1;
    line.block().speed_x = px(2);
    line.world.solid(32, 25, 40, 27);
    std::int32_t time_left = 0x10000;
    CHECK(line.walk(time_left) == NO_OBJECT);
    // The free part starts at the second segment; it wrapped there.
    CHECK(line.entity().arc[1].flag != 0);
    CHECK(line.entity().arc[0].flag == -1);
}

TEST_CASE("a wrap with no turn takes the swing's way as its flag from rules 168", "[line]") {
    struct Case {
        std::int32_t version;
        std::int32_t flag;
    };

    for (const Case test : {Case{167, 0}, Case{168, -1}, Case{335, -1}, Case{336, -0x10000}}) {
        CAPTURE(test.version);
        Hanging line(20, test.version);
        // A swing so slow its step does not turn: the wrap's turn is 0.
        line.block().speed_x = Fixed::from_raw(0x40);
        line.world.solid(32, 18, 33, 19);
        std::int32_t time_left = 0x10000;
        static_cast<void>(line.walk(time_left));
        CHECK(line.entity().arc[0].flag == test.flag);
    }
}

TEST_CASE("the entity's end running into something stops the walk with the time it did not take", "[line]") {
    Hanging line;
    line.block().speed_x = px(2);
    line.world.solid(32, 29, 33, 30);
    std::int32_t time_left = 0x10000;
    CHECK(line.walk(time_left) == line.world.landscape);
    CHECK(time_left == 0x10000);
    CHECK(line.block().x == px(32));
}

TEST_CASE("swinging back past a wrap against its way unwraps the line where the entity fits", "[line]") {
    struct Case {
        std::int32_t version;
        bool blocked;  // the entity would not fit on the straight line
        bool unwraps;
    };

    for (const Case test : {Case{400, false, true}, Case{400, true, false}, Case{30, true, true}}) {
        CAPTURE(test.version, test.blocked);
        Hanging line(20, test.version);
        // Wrapped at the first segment, its flag the other way to the swing.
        line.entity().arc[0].flag = 0x10000;
        line.entity().arc[1].angle_change = 0x100;
        line.block().speed_x = px(2);
        // Away from where it would go back to.
        line.block().x = px(50);
        line.block().y = px(50);

        if (test.blocked) {
            line.world.solid(32, 30, 33, 31);
        }

        std::int32_t time_left = 0x10000;
        CHECK(line.walk(time_left) == NO_OBJECT);
        CHECK((line.entity().arc[0].flag == 0) == test.unwraps);

        if (test.unwraps) {
            CHECK(line.entity().arc[1].angle_change == 0);
            CHECK(time_left == 0x10000);
        }
    }
}

TEST_CASE("a walk of a part of the step takes that part of its steps, rounded", "[line]") {
    // A swing of 2 px is three steps; half the step walks two of them.
    Hanging whole;
    whole.block().speed_x = px(2);
    std::int32_t whole_time = 0x10000;
    CHECK(whole.walk(whole_time) == NO_OBJECT);
    Hanging half;
    half.block().speed_x = px(2);
    std::int32_t time_left = 0x10000;
    std::int32_t part = 0x8000;
    CHECK(half.walk(time_left, &part) == NO_OBJECT);
    CHECK(time_left == 0);
    CHECK(part == 0x8000);
    CHECK(half.block().x != px(32));
    CHECK(half.block().x != whole.block().x);
    // An eighth rounds to no step at all.
    Hanging little;
    little.block().speed_x = px(2);
    time_left = 0x10000;
    part = 0x2000;
    CHECK(little.walk(time_left, &part) == NO_OBJECT);
    CHECK(time_left == 0);
    CHECK(little.block().x == px(32));
}

TEST_CASE("a part walk that stops early leaves the part each step still to come takes", "[line]") {
    // Into something at its first step: three steps to come, half the
    // step's worth among them.
    Hanging hit;
    hit.block().speed_x = px(2);
    hit.world.solid(32, 29, 33, 30);
    std::int32_t time_left = 0x10000;
    std::int32_t part = 0x8000;
    CHECK(hit.walk(time_left, &part) == hit.world.landscape);
    CHECK(part == 0x18000 / 3);
    // A wrap at its first step.
    Hanging wrap;
    wrap.block().speed_x = px(2);
    wrap.world.solid(32, 17, 40, 19);
    time_left = 0x10000;
    part = 0x8000;
    CHECK(wrap.walk(time_left, &part) == NO_OBJECT);
    CHECK(part == 0x18000 / 3);
    // An unwrap at its first step.
    Hanging unwrap;
    unwrap.entity().arc[0].flag = 0x10000;
    unwrap.entity().arc[1].angle_change = 0x100;
    unwrap.block().speed_x = px(2);
    unwrap.block().x = px(50);
    unwrap.block().y = px(50);
    time_left = 0x10000;
    part = 0x8000;
    CHECK(unwrap.walk(time_left, &part) == NO_OBJECT);
    CHECK(unwrap.entity().arc[0].flag == 0);
    CHECK(part == 0x18000 / 3);
}

TEST_CASE("a step from or onto the wrap's heading counts as passing it", "[line]") {
    struct Case {
        std::int32_t flag;     // the wrap's way
        std::int32_t start;    // the free part's heading less the wrap's
        std::int32_t speed_x;  // 16.16
        bool unwraps;
    };

    for (const Case test :
         {Case{0x10000, 0x100, 0x20000, true}, Case{0x10000, 0, 0x20000, true}, Case{0x10000, -0x100, 0x20000, false},
          Case{-0x10000, -0x100, -0x20000, true}, Case{-0x10000, 0x100, -0x20000, false},
          // A step that does not turn stays on the wrap's heading.
          Case{0x10000, 0, 0x40, false},
          // A wrap the way the swing goes is not asked about.
          Case{-0x10000, 0x100, 0x20000, false}}) {
        CAPTURE(test.flag, test.start, test.speed_x);
        Hanging line;
        line.entity().arc[0].flag = test.flag;
        line.entity().arc[1].angle_change = test.start;
        line.block().speed_x = Fixed::from_raw(test.speed_x);
        std::int32_t time_left = 0x10000;
        static_cast<void>(line.walk(time_left));
        CHECK((line.entity().arc[0].flag == 0) == test.unwraps);
    }
}

TEST_CASE("the physics' step on a line: hold, air, up to ten walks, the facing and the slowing near the top",
          "[line]") {
    // Through the physics pass, with no gravity: the line alone moves it.
    Hanging calm;
    calm.block().speed_x = px(2);
    calm.world.with_delivery([](MatchDelivery& delivery) { run_physics(delivery); });
    CHECK(calm.block().accelerated == 0);
    CHECK(calm.block().x != px(32));

    // The hold lost: the entity falls off.
    Hanging lost;
    lost.world.state.landscape.mask = testing::empty_mask(64, 64);
    lost.swing();
    CHECK(lost.block().projectile_physics == 0);

    // The air slows it, then it walks.
    Hanging airy;
    airy.block().air_resistance = Fixed::from_raw(0x8000);
    airy.block().speed_x = px(2);
    airy.block().spin = 9;
    airy.swing();
    CHECK(airy.block().spin == 0);
    CHECK(airy.block().angle == static_cast<std::uint32_t>((airy.entity().arc[0].angle_change - 0x8000) & 0xFFFF));
    CHECK(airy.entity().arc[0].angle_change != DOWN);

    // Into the landscape at every walk's first step: each hit bounces it
    // back, slower, and it walks again, ten walks at most.
    Hanging stuck;
    stuck.block().speed_x = px(2);
    stuck.block().restitution = Fixed::from_int(1);
    stuck.world.solid(31, 29, 34, 30);
    stuck.swing();
    // Ten bounces, an even number: its speed is back where it was.
    CHECK(stuck.block().speed_x == px(2));
    CHECK(stuck.block().x == px(32));
}

TEST_CASE("swinging up into the top, an entity on a line slows", "[line]") {
    struct Case {
        std::int32_t heading;  // the line's
        std::int32_t speed_x;
        bool slows;
    };

    for (const Case test :
         {Case{0x1000, -2, true}, Case{0x1000, 2, false}, Case{0xF000, 2, true}, Case{0x6000, -2, false}}) {
        CAPTURE(test.heading, test.speed_x);
        // A line of a pixel: no walk changes the speed.
        Hanging line(1);
        line.entity().arc[0].angle_change = test.heading;
        line.block().speed_x = px(test.speed_x);
        line.swing();
        const Fixed expected = Fixed::from_raw(test.speed_x * 0x10000);
        CHECK((line.block().speed_x != expected) == test.slows);
    }
}

namespace {

// Where a hold of `reach` (16.16) from (anchor_x, anchor_y) puts an entity
// whose offset from the anchor was (off_x, off_y) pixels: along the angle
// takes, atan2 of (off_x, -off_y).
struct HoldPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint16_t angle = 0;
};

HoldPoint hold_point(std::int32_t anchor_x, std::int32_t anchor_y, std::int32_t off_x, std::int32_t off_y,
                     std::int32_t reach) {
    const wh::math::Angle angle = wh::math::atan2(px(off_x), px(-off_y));
    const std::int32_t along_x = (Fixed::from_raw(reach) * wh::math::sine(angle)).raw();
    const std::int32_t along_y = (Fixed::from_raw(reach) * wh::math::cosine(angle)).raw();
    return {.x = px(anchor_x).raw() + along_x, .y = px(anchor_y).raw() - along_y, .angle = angle.units};
}

}  // namespace

TEST_CASE("before logic version 35 a hold is taken from the first pixel round the entity 10 pixels from the anchor",
          "[line]") {
    TestWorld world;
    world.state.settings.logic_version = 34;
    const ObjectId stone = world.add_stone(32, 40);
    EntityBase& entity = *entity_of(world.state, stone);
    // The row above is 9 pixels from (32, 30); the first pixel 10 away is to
    // the left, (31, 40): sqrt(101) to eight bits is 10.
    REQUIRE(wh::math::distance(px(-1), px(10)) == px(10));
    REQUIRE(hold_line_around(world.state, stone, px(32).raw(), px(30).raw()));
    const HoldPoint point = hold_point(32, 30, -1, 10, px(10).raw());
    CHECK(entity.block.x.raw() == point.x);
    CHECK(entity.block.y.raw() == point.y);
    CHECK(entity.block.x.whole() == 31);
    CHECK(entity.block.y.whole() == 39);
    CHECK(entity.block.projectile_physics == 1);
    CHECK(entity.block.arc_a == px(32));
    CHECK(entity.block.arc_b == px(30));
    CHECK(entity.block.arc_phase == px(10).raw());
    CHECK(entity.arc.front().angle_change == point.angle);
}

TEST_CASE("before logic version 35 a hold goes a pixel nearer when its point is taken", "[line]") {
    TestWorld world;
    world.state.settings.logic_version = 34;
    // The first pixel round (32, 40), (31, 39), is 10 from (32, 29); its
    // point lands in (31, 38).
    world.solid(31, 38, 32, 39);
    const ObjectId stone = world.add_stone(32, 40);
    EntityBase& entity = *entity_of(world.state, stone);
    REQUIRE(hold_line_around(world.state, stone, px(32).raw(), px(29).raw()));
    const HoldPoint point = hold_point(32, 29, -1, 10, px(9).raw());
    CHECK(entity.block.x.raw() == point.x);
    CHECK(entity.block.y.raw() == point.y);
    CHECK(entity.block.x.whole() == 31);
    CHECK(entity.block.y.whole() == 37);
    CHECK(entity.block.arc_phase == px(9).raw());
}

TEST_CASE("before logic version 35 a pixel whose point and nearer point are both taken is passed by", "[line]") {
    // The first pixel round (32, 40), (31, 39), is 10 from (32, 29); its
    // point lands in (31, 38) and the nearer one in (31, 37), both taken.
    // The next pixel, (32, 39), hangs straight down.
    TestWorld world;
    world.state.settings.logic_version = 34;
    world.solid(31, 37, 32, 39);
    const ObjectId stone = world.add_stone(32, 40);
    EntityBase& entity = *entity_of(world.state, stone);
    REQUIRE(hold_line_around(world.state, stone, px(32).raw(), px(29).raw()));
    CHECK(entity.block.x == px(32));
    CHECK(entity.block.y == px(39));
    CHECK(entity.block.arc_phase == px(10).raw());
    CHECK(entity.arc.front().angle_change == DOWN);
}

TEST_CASE("before logic version 35 a hold is measured from wherever the last move left the entity", "[line]") {
    TestWorld world;
    world.state.settings.logic_version = 34;
    // The first pixel round it is taken: from its own place, 10 straight
    // below (32, 30), it hangs where it is.
    world.solid(31, 39, 32, 40);
    const ObjectId stone = world.add_stone(32, 40);
    EntityBase& entity = *entity_of(world.state, stone);
    REQUIRE(hold_line_around(world.state, stone, px(32).raw(), px(30).raw()));
    CHECK(entity.block.x == px(32));
    CHECK(entity.block.y == px(40));
    CHECK(entity.block.arc_phase == px(10).raw());
    CHECK(entity.arc.front().angle_change == DOWN);
}

TEST_CASE("before logic version 35 no hold is taken near the anchor or on a line, and the entity goes back", "[line]") {
    TestWorld world;
    world.state.settings.logic_version = 34;
    const ObjectId stone = world.add_stone(32, 40);
    EntityBase& entity = *entity_of(world.state, stone);
    CHECK_FALSE(hold_line_around(world.state, stone, px(32).raw(), px(35).raw()));
    CHECK(entity.block.x == px(32));
    CHECK(entity.block.y == px(40));
    CHECK(entity.block.projectile_physics == 0);

    Hanging line(20, 34);
    CHECK_FALSE(hold_line_around(line.world.state, line.stone, px(32).raw(), px(10).raw()));
    CHECK(line.block().x == px(32));
    CHECK(line.block().y == px(30));
    CHECK(line.block().arc_phase == px(20).raw());
}
