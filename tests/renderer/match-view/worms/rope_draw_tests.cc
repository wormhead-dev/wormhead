// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's ninja rope: flying out with its tip, and holding,
// link by link.
#include <wh/renderer/match_view/worms/rope_draw.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::Polyline;
using wh::renderer::PolylineVertex;
using wh::renderer::SortKey;
using wh::renderer::TwoColourPolyline;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::RopeScene;
using wh::renderer::match_view::RopeShotScene;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

constexpr std::int32_t QUARTER_TURN = 0x4000;
constexpr std::int32_t EIGHTH_TURN = 0x2000;
constexpr std::int32_t DIAGONAL = 46340;  // the sine of an eighth turn

PolylineVertex at(std::int32_t x, std::int32_t y) { return {.x = px(x), .y = px(y)}; }

PolylineVertex raw(std::int32_t x, std::int32_t y) { return {.x = Fixed::from_raw(x), .y = Fixed::from_raw(y)}; }

RopeShotScene shot() {
    return {.x = px(100),
            .y = px(200),
            .flying = true,
            .angle = 0,
            .length = px(30).raw(),
            .between_frames = 0x8000,
            .logic_version = 287,
            .colour_a = 3,
            .colour_b = 4};
}

std::vector<wh::renderer::Record> drawn(const RopeShotScene& worm) {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_rope_shot(worm, list);
    return {list.records().begin(), list.records().end()};
}

std::vector<wh::renderer::Record> drawn(const RopeScene& rope) {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_rope(rope, list);
    return {list.records().begin(), list.records().end()};
}

}  // namespace

TEST_CASE("a rope flies out 20 pixels a frame past its length, its tip at its end", "[worms][rope]") {
    const auto records = drawn(shot());
    REQUIRE(records.size() == 2);
    CHECK(std::get<TwoColourPolyline>(records[0]) ==
          TwoColourPolyline{.colour_a = 3, .colour_b = 4, .vertices = {at(100, 200), at(100, 240)}});
    CHECK(std::get<WorldSprite>(records[1]) ==
          WorldSprite{.key = SortKey{0x40000}, .x = px(100), .y = px(240), .sprite = 68, .phase = 0x8000});

    auto right = shot();
    right.angle = QUARTER_TURN;
    const auto across = drawn(right);
    CHECK(std::get<TwoColourPolyline>(across[0]).vertices[1] == at(140, 200));
    CHECK(std::get<WorldSprite>(across[1]).phase == 0x4000);
}

TEST_CASE("no rope flies while the worm is not firing it", "[worms][rope]") {
    auto worm = shot();
    worm.flying = false;
    CHECK(drawn(worm).empty());
}

TEST_CASE("a rope that would wrap past 2^31 stops where it would, without its tip", "[worms][rope]") {
    auto worm = shot();
    worm.angle = QUARTER_TURN;
    worm.x = Fixed::from_raw(0x7FFF0000);
    worm.length = px(2).raw();
    worm.between_frames = 0;
    const auto stopped = drawn(worm);
    REQUIRE(stopped.size() == 1);
    CHECK(std::get<TwoColourPolyline>(stopped[0]).vertices[1] == raw(0x7FFF0000, px(200).raw()));

    // Before logic version 287 it wraps, its tip drawn where it wrapped to.
    worm.logic_version = 286;
    const auto wrapped = drawn(worm);
    REQUIRE(wrapped.size() == 2);
    CHECK(std::get<TwoColourPolyline>(wrapped[0]).vertices[1] ==
          raw(static_cast<std::int32_t>(0x80010000), px(200).raw()));
}

TEST_CASE("a rope wrapping only downward stops at the worm", "[worms][rope]") {
    auto worm = shot();
    worm.y = Fixed::from_raw(0x7FFF0000);
    worm.length = px(2).raw();
    worm.between_frames = 0;
    const auto stopped = drawn(worm);
    REQUIRE(stopped.size() == 1);
    CHECK(std::get<TwoColourPolyline>(stopped[0]).vertices[1] == raw(px(100).raw(), 0x7FFF0000));
}

TEST_CASE("a rope wrapping both ways stops at the nearer wrap", "[worms][rope]") {
    auto worm = shot();
    worm.angle = EIGHTH_TURN;
    worm.length = 0x01000000;
    worm.between_frames = 0;
    // Across wraps first: one step of the diagonal.
    worm.x = Fixed::from_raw(0x7FFF0000);
    worm.y = Fixed::from_raw(0x7FF00000);
    auto records = drawn(worm);
    REQUIRE(records.size() == 1);
    CHECK(std::get<TwoColourPolyline>(records[0]).vertices[1] == raw(0x7FFF0000 + DIAGONAL, 0x7FF00000 + DIAGONAL));
    // Down wraps first.
    worm.x = Fixed::from_raw(0x7FF00000);
    worm.y = Fixed::from_raw(0x7FFF0000);
    records = drawn(worm);
    CHECK(std::get<TwoColourPolyline>(records[0]).vertices[1] == raw(0x7FF00000 + DIAGONAL, 0x7FFF0000 + DIAGONAL));
}

TEST_CASE("a held rope runs from its cuff link by link to the worm", "[worms][rope]") {
    const std::array<std::int32_t, 3> turns{0, 0, QUARTER_TURN};
    RopeScene rope{.holding = true,
                   .anchor_x = px(50),
                   .anchor_y = px(10),
                   .turns = turns,
                   .links = 3,
                   .x = px(58),
                   .y = px(-6),
                   .colour_a = 7,
                   .colour_b = 0};
    auto records = drawn(rope);
    REQUIRE(records.size() == 2);
    CHECK(std::get<WorldSprite>(records[0]) ==
          WorldSprite{.key = SortKey{0xDFFFF}, .x = px(50), .y = px(10), .sprite = 69, .phase = 0x8100});
    // In one colour, a corner only where it turns.
    CHECK(std::get<Polyline>(records[1]) == Polyline{.colour = 7, .vertices = {at(50, 10), at(50, -6), at(58, -6)}});

    // In two colours, a corner at every link.
    rope.colour_b = 9;
    records = drawn(rope);
    CHECK(std::get<TwoColourPolyline>(records[1]) ==
          TwoColourPolyline{.colour_a = 7, .colour_b = 9, .vertices = {at(50, 10), at(50, 2), at(50, -6), at(58, -6)}});
}

TEST_CASE("a rope with no links is its cuff and the worm", "[worms][rope]") {
    const std::array<std::int32_t, 1> turns{0x300};
    const RopeScene rope{
        .holding = true, .anchor_x = px(1), .anchor_y = px(2), .turns = turns, .links = 0, .x = px(3), .y = px(4)};
    const auto records = drawn(rope);
    REQUIRE(records.size() == 2);
    CHECK(std::get<WorldSprite>(records[0]).phase == 0x8400);
    CHECK(std::get<Polyline>(records[1]).vertices == std::vector{at(3, 4)});
}

TEST_CASE("no rope is drawn while it holds nothing", "[worms][rope]") {
    const std::array<std::int32_t, 1> turns{0};
    CHECK(drawn(RopeScene{.holding = false, .turns = turns}).empty());
}

TEST_CASE("a ninja rope and its tip are not readable marks", "[worms][rope]") {
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_rope_shot(shot(), list);
    REQUIRE(list.records().size() == 2);
    CHECK(list.readable()[0] == 0);
    CHECK(list.readable()[1] == 0);
}
