// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::DrawList: the positions each pusher rounds to whole pixels,
// the 2048-record and 64 KiB limits, and refusals that change nothing.
#include <wh/renderer/list/draw_list.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>

using wh::math::Fixed;
using wh::renderer::DrawList;

namespace {

Fixed raw(std::int32_t value) { return Fixed::from_raw(value); }

constexpr std::int32_t FRACTION = 0x8001;

template <typename Alternative>
const Alternative& last(const DrawList& list) {
    return std::get<Alternative>(list.records().back());
}

}  // namespace

TEST_CASE("pushers round the positions they store to whole pixels", "[draw list]") {
    DrawList list;
    REQUIRE(list.push(wh::renderer::FillArea{.colour = 7,
                                             .left = raw(0x10000 + FRACTION),
                                             .top = raw(-0x10000 + FRACTION),
                                             .right = raw(0x7FFFFFFF),
                                             .bottom = raw(0x30000 + FRACTION),
                                             .depth = raw(0x40000 + FRACTION)}));
    const auto& fill = last<wh::renderer::FillArea>(list);
    CHECK(fill.left == raw(0x10000));
    CHECK(fill.top == raw(-0x10000));
    CHECK(fill.right == raw(0x7FFF0000));
    CHECK(fill.bottom == raw(0x30000));
    CHECK(fill.depth == raw(0x40000));
    CHECK(fill.colour == 7);

    REQUIRE(list.push(wh::renderer::ScreenImage{.x = raw(0x20000 + FRACTION), .y = raw(FRACTION), .source_top = 3}));
    CHECK(last<wh::renderer::ScreenImage>(list).x == raw(0x20000));
    CHECK(last<wh::renderer::ScreenImage>(list).y == raw(0));
    CHECK(last<wh::renderer::ScreenImage>(list).source_top == 3);

    REQUIRE(list.push(wh::renderer::WorldImage{.x = raw(FRACTION), .y = raw(-FRACTION)}));
    CHECK(last<wh::renderer::WorldImage>(list).y == raw(-0x10000));

    REQUIRE(list.push(wh::renderer::ScreenSprite{.x = raw(FRACTION), .y = raw(FRACTION), .phase = FRACTION}));
    CHECK(last<wh::renderer::ScreenSprite>(list).x == raw(0));
    CHECK(last<wh::renderer::ScreenSprite>(list).phase == FRACTION);

    REQUIRE(list.push(wh::renderer::WorldSprite{.x = raw(0x50000 + FRACTION), .y = raw(FRACTION)}));
    CHECK(last<wh::renderer::WorldSprite>(list).x == raw(0x50000));

    REQUIRE(list.push(wh::renderer::LayerSprite{
        .projection = 1, .x = raw(FRACTION), .y = raw(FRACTION), .override_depth = raw(0x60000 + FRACTION)}));
    CHECK(last<wh::renderer::LayerSprite>(list).override_depth == raw(0x60000));
    CHECK(last<wh::renderer::LayerSprite>(list).projection == 1);

    REQUIRE(list.push(wh::renderer::Landscape{.x = raw(FRACTION), .y = raw(0x70000 + FRACTION), .max_height = 9}));
    CHECK(last<wh::renderer::Landscape>(list).y == raw(0x70000));
    CHECK(last<wh::renderer::Landscape>(list).max_height == 9);
}

TEST_CASE("polylines, dots and the sky strips keep their positions whole", "[draw list]") {
    DrawList list;
    const wh::renderer::PolylineVertex vertex{.x = raw(FRACTION), .y = raw(FRACTION), .depth = raw(FRACTION)};
    REQUIRE(list.push(wh::renderer::Polyline{.colour = 1, .vertices = {vertex, vertex}}));
    CHECK(last<wh::renderer::Polyline>(list).vertices.front() == vertex);
    REQUIRE(list.push(wh::renderer::TwoColourPolyline{.vertices = {vertex}}));
    CHECK(last<wh::renderer::TwoColourPolyline>(list).vertices.front() == vertex);
    REQUIRE(list.push(wh::renderer::OutlinedDot{.x = raw(FRACTION), .y = raw(FRACTION)}));
    CHECK(last<wh::renderer::OutlinedDot>(list).x == raw(FRACTION));
    REQUIRE(list.push(wh::renderer::TiledBackground{.depth = raw(FRACTION), .screen_anchored = true}));
    CHECK(last<wh::renderer::TiledBackground>(list).depth == raw(FRACTION));
    CHECK(last<wh::renderer::TiledBackground>(list).screen_anchored);
}

TEST_CASE("the 2049th record is refused", "[draw list]") {
    DrawList list;

    for (std::size_t index = 0; index < wh::renderer::MAX_RECORDS; ++index) {
        REQUIRE(list.push(wh::renderer::WorldSprite{}));
    }

    // 2048 * 24 bytes leave room, but not a record slot.
    CHECK(list.free_bytes() == wh::renderer::POOL_BYTES - (2048 * 24));
    CHECK_FALSE(list.push(wh::renderer::WorldSprite{}));
    CHECK(list.records().size() == wh::renderer::MAX_RECORDS);
}

TEST_CASE("a record larger than the pool's remainder is refused", "[draw list]") {
    DrawList list;

    for (int index = 0; index < 1260; ++index) {
        REQUIRE(list.push(wh::renderer::WorldImage{}));
    }

    CHECK(list.free_bytes() == 16);
    CHECK_FALSE(list.push(wh::renderer::WorldSprite{}));
    CHECK(list.free_bytes() == 16);
    CHECK(list.records().size() == 1260);

    DrawList lines;
    REQUIRE(lines.push(wh::renderer::Polyline{.vertices = std::vector<wh::renderer::PolylineVertex>(5000)}));
    CHECK(lines.free_bytes() == wh::renderer::POOL_BYTES - (28 + (12 * 5000)));
    CHECK_FALSE(lines.push(wh::renderer::Polyline{.vertices = std::vector<wh::renderer::PolylineVertex>(500)}));
    CHECK(lines.records().size() == 1);
}

TEST_CASE("clearing empties the list and frees the pool", "[draw list]") {
    DrawList list;
    REQUIRE(list.push(wh::renderer::Landscape{}));
    list.clear();
    CHECK(list.records().empty());
    CHECK(list.free_bytes() == wh::renderer::POOL_BYTES);
}
