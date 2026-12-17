// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::drain: the draw order (largest key first, equal keys in the
// order the game's sort leaves them in), each record type's projection and
// driver call, and the records the game skips or stops on.
#include <wh/renderer/resolve/drain.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::math::Fixed;
using wh::renderer::Camera;
using wh::renderer::DrainError;
using wh::renderer::DrawList;
using wh::renderer::SortKey;
namespace driver = wh::renderer::driver;

namespace {

constexpr Fixed raw(std::int32_t value) { return Fixed::from_raw(value); }

constexpr Fixed pixels(std::int32_t value) { return Fixed::from_int(value); }

// A depth whose projection is refused, and one whose division faults.
constexpr Fixed REFUSED_DEPTH = Fixed::from_raw(-0x1000000);
constexpr Fixed FAULTING_DEPTH = Fixed::from_raw(-0xFFFFFF);

std::vector<driver::Call> drained(const DrawList& list, const Camera& camera = {}) {
    auto calls = wh::renderer::drain(list, camera);
    REQUIRE(calls.has_value());
    return *calls;
}

DrawList list_of(std::initializer_list<wh::renderer::Record> records) {
    DrawList list;

    for (const wh::renderer::Record& record : records) {
        REQUIRE(list.push(record));
    }

    return list;
}

driver::DrawSprite sprite_call(std::uint32_t sprite) {
    return {.x = Fixed{}, .y = Fixed{}, .sprite = sprite, .phase = 0};
}

}  // namespace

TEST_CASE("the largest key is drawn first", "[drain]") {
    const DrawList list = list_of({wh::renderer::WorldSprite{.key = SortKey{5}, .sprite = 1},
                                   wh::renderer::WorldSprite{.key = SortKey{1}, .sprite = 2},
                                   wh::renderer::WorldSprite{.key = SortKey{3}, .sprite = 3}});
    CHECK(drained(list) == std::vector<driver::Call>{sprite_call(1), sprite_call(3), sprite_call(2)});
}

TEST_CASE("equal keys are drawn in the reverse of the game's sort order", "[drain]") {
    // The sort leaves three equal keys as pushed 1, 2, 0; the drain walks back.
    const DrawList list = list_of({wh::renderer::WorldSprite{.sprite = 10}, wh::renderer::WorldSprite{.sprite = 11},
                                   wh::renderer::WorldSprite{.sprite = 12}});
    CHECK(drained(list) == std::vector<driver::Call>{sprite_call(10), sprite_call(12), sprite_call(11)});
}

TEST_CASE("an empty list makes no calls", "[drain]") { CHECK(drained(DrawList{}).empty()); }

TEST_CASE("each call can be told its record's key", "[drain]") {
    const auto vertex = [](std::int32_t x) { return wh::renderer::PolylineVertex{.x = pixels(x), .y = pixels(0)}; };
    // Polylines are at key 0xE0000.
    const DrawList list =
        list_of({wh::renderer::WorldSprite{.key = SortKey{0xF0000}, .sprite = 1},
                 wh::renderer::Polyline{.vertices = {vertex(0), vertex(1), vertex(2)}}, wh::renderer::Polyline{},
                 wh::renderer::WorldSprite{.key = SortKey{1}, .sprite = 2}});
    std::vector<SortKey> keys{SortKey{9}};
    const auto calls = wh::renderer::drain(list, {}, &keys);
    REQUIRE(calls.has_value());
    // The polyline of no vertices makes no call and no key; the old keys go.
    CHECK(calls->size() == 4);
    CHECK(keys == std::vector<SortKey>{SortKey{0xF0000}, SortKey{0xE0000}, SortKey{0xE0000}, SortKey{1}});
}

TEST_CASE("each call can be told whether its record is readable", "[drain]") {
    const auto vertex = [](std::int32_t x) { return wh::renderer::PolylineVertex{.x = pixels(x), .y = pixels(0)}; };
    DrawList list;
    REQUIRE(list.push(wh::renderer::WorldImage{.key = SortKey{5}}));
    REQUIRE(list.push(wh::renderer::WorldSprite{.key = SortKey{3}}, true));
    REQUIRE(list.push(wh::renderer::Polyline{.vertices = {vertex(0), vertex(1)}}, true));
    std::vector<std::uint8_t> readable{9};
    const auto calls = wh::renderer::drain(list, {}, nullptr, nullptr, &readable);
    REQUIRE(calls.has_value());
    // The polyline draws first (its own key 0xE0000), then the sprite, then
    // the image; the readable marks follow the drawn calls.
    CHECK(readable == std::vector<std::uint8_t>{1, 0, 1});
    CHECK(std::vector<std::uint8_t>(list.readable().begin(), list.readable().end()) ==
          std::vector<std::uint8_t>{0, 1, 1});

    // Clearing the list clears the marks too.
    list.clear();
    CHECK(list.readable().empty());
}

TEST_CASE("each call can be told its record's type, and whether it is placed on the screen", "[drain]") {
    using wh::renderer::RecordType;
    const auto vertex = [](std::int32_t x) { return wh::renderer::PolylineVertex{.x = pixels(x), .y = pixels(0)}; };
    const DrawList list = list_of({wh::renderer::ScreenSprite{.key = SortKey{0xF0000}, .sprite = 1},
                                   wh::renderer::Polyline{.vertices = {vertex(0), vertex(1), vertex(2)}},
                                   wh::renderer::ScreenImage{.key = SortKey{2}},
                                   wh::renderer::WorldSprite{.key = SortKey{1}, .sprite = 2}});
    std::vector<RecordType> types{RecordType::LANDSCAPE};
    const auto calls = wh::renderer::drain(list, {}, nullptr, &types);
    REQUIRE(calls.has_value());
    CHECK(types == std::vector<RecordType>{RecordType::SCREEN_SPRITE, RecordType::POLYLINE, RecordType::POLYLINE,
                                           RecordType::SCREEN_IMAGE, RecordType::WORLD_SPRITE});
    CHECK(wh::renderer::on_screen(RecordType::SCREEN_IMAGE));
    CHECK(wh::renderer::on_screen(RecordType::SCREEN_SPRITE));

    for (const RecordType type : {RecordType::FILL_AREA, RecordType::WORLD_IMAGE, RecordType::WORLD_SPRITE,
                                  RecordType::LAYER_SPRITE, RecordType::POLYLINE, RecordType::TWO_COLOUR_POLYLINE,
                                  RecordType::OUTLINED_DOT, RecordType::TILED_BACKGROUND, RecordType::LANDSCAPE}) {
        CHECK_FALSE(wh::renderer::on_screen(type));
    }
}

TEST_CASE("a fill projects both corners at its depth and keeps unbounded edges", "[drain]") {
    const Camera camera{.x = pixels(10), .y = pixels(20)};
    CHECK(drained(list_of({wh::renderer::FillArea{.colour = 4,
                                                  .left = pixels(15),
                                                  .top = pixels(30),
                                                  .right = pixels(110),
                                                  .bottom = pixels(220),
                                                  .depth = raw(0x1000000)}}),
                  camera) == std::vector<driver::Call>{driver::FillRect{2, 5, 50, 100, 4}});
    CHECK(drained(list_of({wh::renderer::FillArea{.colour = 1,
                                                  .left = raw(INT32_MIN),
                                                  .top = raw(INT32_MIN),
                                                  .right = raw(0x7FFF0000),
                                                  .bottom = raw(0x7FFF0000)}}),
                  camera) == std::vector<driver::Call>{driver::FillRect{-0x8000, -0x8000, 0x7FFF, 0x7FFF, 1}});
    // Only one edge unbounded: the other three are projected.
    CHECK(drained(list_of({wh::renderer::FillArea{
                      .left = pixels(11), .top = pixels(21), .right = raw(0x7FFF0000), .bottom = pixels(22)}}),
                  camera) == std::vector<driver::Call>{driver::FillRect{1, 1, 0x7FFF, 2, 0}});
}

TEST_CASE("a fill at a refused depth makes no call", "[drain]") {
    CHECK(drained(list_of({wh::renderer::FillArea{.depth = REFUSED_DEPTH}})).empty());
    // The pusher rounds the depth, so one that would fault arrives refused.
    CHECK(drained(list_of({wh::renderer::FillArea{.depth = FAULTING_DEPTH}})).empty());
}

TEST_CASE("screen pictures and sprites are not moved by the camera", "[drain]") {
    const Camera camera{.x = pixels(500), .y = pixels(500)};
    const DrawList list =
        list_of({wh::renderer::ScreenImage{.key = SortKey{2},
                                           .x = pixels(3),
                                           .y = pixels(4),
                                           .image = wh::renderer::ImageId{8},
                                           .source_top = 1,
                                           .source_right = 20,
                                           .source_bottom = 10,
                                           .blit_flags = 0x100000},
                 wh::renderer::ScreenSprite{
                     .key = SortKey{1}, .x = pixels(6), .y = pixels(7), .sprite = 594, .phase = 0x18000}});
    CHECK(drained(list, camera) ==
          std::vector<driver::Call>{
              driver::DrawImage{pixels(3), pixels(4), wh::renderer::ImageId{8}, 0, 1, 20, 10, 0x100000},
              driver::DrawSprite{pixels(6), pixels(7), 594, 0x18000}});
}

TEST_CASE("world pictures and sprites move with the camera", "[drain]") {
    const Camera camera{.x = pixels(100), .y = pixels(50)};
    const DrawList list = list_of(
        {wh::renderer::WorldImage{.key = SortKey{2},
                                  .x = pixels(130),
                                  .y = pixels(60),
                                  .image = wh::renderer::ImageId{3},
                                  .source_right = 12,
                                  .source_bottom = 8,
                                  .blit_flags = 5},
         wh::renderer::WorldSprite{.key = SortKey{1}, .x = pixels(90), .y = pixels(40), .sprite = 7, .phase = 9}});
    CHECK(drained(list, camera) ==
          std::vector<driver::Call>{driver::DrawImage{pixels(30), pixels(10), wh::renderer::ImageId{3}, 0, 0, 12, 8, 5},
                                    driver::DrawSprite{pixels(-10), pixels(-10), 7, 9}});
}

TEST_CASE("a layer sprite without flags is projected once at depth 0", "[drain]") {
    const Camera camera{.x = pixels(100), .y = pixels(50)};
    CHECK(drained(list_of({wh::renderer::LayerSprite{
                      .x = pixels(200), .y = pixels(150), .override_depth = raw(0x1000000), .sprite = 620}}),
                  camera) == std::vector<driver::Call>{driver::DrawSprite{pixels(100), pixels(100), 620, 0}});
}

TEST_CASE("a layer sprite's flags take x or y from its override depth", "[drain]") {
    const Camera camera{.x = pixels(100), .y = pixels(50)};
    const auto layer = [](std::uint32_t projection) {
        return wh::renderer::LayerSprite{.projection = projection,
                                         .x = pixels(200),
                                         .y = pixels(150),
                                         .override_depth = raw(0x1000000),
                                         .sprite = 621,
                                         .phase = 3};
    };
    CHECK(drained(list_of({layer(wh::renderer::LayerSprite::OVERRIDE_X)}), camera) ==
          std::vector<driver::Call>{driver::DrawSprite{pixels(50), pixels(100), 621, 3}});
    CHECK(drained(list_of({layer(wh::renderer::LayerSprite::OVERRIDE_Y)}), camera) ==
          std::vector<driver::Call>{driver::DrawSprite{pixels(100), pixels(50), 621, 3}});
    // A flag outside bits 0..2 still takes both projections and overrides nothing.
    CHECK(drained(list_of({layer(8)}), camera) ==
          std::vector<driver::Call>{driver::DrawSprite{pixels(100), pixels(100), 621, 3}});
}

TEST_CASE("the parallax flag projects both positions from the anchor", "[drain]") {
    const Camera camera{.x = pixels(300), .y = pixels(200), .anchor_x = pixels(100), .anchor_y = pixels(100)};
    // x at the override depth: origin 200; y at depth 0: origin 200.
    CHECK(drained(list_of({wh::renderer::LayerSprite{
                      .projection = wh::renderer::LayerSprite::PARALLAX | wh::renderer::LayerSprite::OVERRIDE_X,
                      .x = pixels(350),
                      .y = pixels(250),
                      .override_depth = raw(0x1000000),
                      .sprite = 622}}),
                  camera) == std::vector<driver::Call>{driver::DrawSprite{pixels(150), pixels(50), 622, 0}});
}

TEST_CASE("a layer sprite whose override depth is refused makes no call", "[drain]") {
    const auto layer = [](Fixed depth) {
        return wh::renderer::LayerSprite{.projection = wh::renderer::LayerSprite::OVERRIDE_Y, .override_depth = depth};
    };
    CHECK(drained(list_of({layer(REFUSED_DEPTH)})).empty());
    // Rounded by the pusher: a depth that would fault arrives refused.
    CHECK(drained(list_of({layer(FAULTING_DEPTH)})).empty());
}

TEST_CASE("a polyline draws a segment between each pair of vertices", "[drain]") {
    const Camera camera{.x = pixels(10), .y = pixels(10)};
    const auto vertex = [](std::int32_t x, std::int32_t y, Fixed depth = {}) {
        return wh::renderer::PolylineVertex{.x = pixels(x), .y = pixels(y), .depth = depth};
    };
    CHECK(drained(
              list_of(
                  {wh::renderer::Polyline{.colour = 6, .vertices = {vertex(10, 10), vertex(20, 10), vertex(20, 30)}}}),
              camera) == std::vector<driver::Call>{driver::DrawLine{pixels(0), pixels(0), pixels(10), pixels(0), 6},
                                                   driver::DrawLine{pixels(10), pixels(0), pixels(10), pixels(20), 6}});
    // A refused vertex ends the polyline; a refused first vertex draws nothing.
    CHECK(drained(list_of({wh::renderer::Polyline{
                      .vertices = {vertex(10, 10), vertex(11, 10), vertex(12, 10, REFUSED_DEPTH), vertex(13, 10)}}}),
                  camera) ==
          std::vector<driver::Call>{driver::DrawLine{pixels(0), pixels(0), pixels(1), pixels(0), 0}});
    CHECK(drained(list_of({wh::renderer::Polyline{.vertices = {vertex(1, 1, REFUSED_DEPTH), vertex(2, 2)}}})).empty());
    // Fewer than two vertices draw nothing.
    CHECK(drained(list_of({wh::renderer::Polyline{.vertices = {vertex(1, 1)}}, wh::renderer::Polyline{}})).empty());
    CHECK(wh::renderer::drain(
              list_of({wh::renderer::Polyline{.vertices = {vertex(1, 1), vertex(2, 2, FAULTING_DEPTH)}}}), {}) ==
          std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
    CHECK(wh::renderer::drain(list_of({wh::renderer::Polyline{.vertices = {vertex(1, 1, FAULTING_DEPTH)}}}), {}) ==
          std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
}

TEST_CASE("a two-colour polyline passes both colours", "[drain]") {
    const wh::renderer::PolylineVertex from{.x = pixels(1), .y = pixels(2)};
    const wh::renderer::PolylineVertex to{.x = pixels(3), .y = pixels(4)};
    CHECK(drained(list_of({wh::renderer::TwoColourPolyline{.colour_a = 8, .colour_b = 9, .vertices = {from, to}}})) ==
          std::vector<driver::Call>{driver::DrawTwoColourLine{pixels(1), pixels(2), pixels(3), pixels(4), 8, 9}});
}

TEST_CASE("an outlined dot is drawn at whole pixels", "[drain]") {
    const Camera camera{.x = pixels(5), .y = pixels(5)};
    CHECK(drained(list_of({wh::renderer::OutlinedDot{
                      .fill_colour = 2, .outline_colour = 3, .x = raw(0x148000), .y = raw(-0x8000)}}),
                  camera) == std::vector<driver::Call>{driver::DrawOutlinedDot{15, -6, 2, 3}});
}

TEST_CASE("the sky strips scroll vertically from world y -256", "[drain]") {
    const Camera camera{.x = pixels(-100), .y = pixels(44)};
    const wh::renderer::ImageId image{2};
    CHECK(drained(list_of({wh::renderer::TiledBackground{.image = image}}), camera) ==
          std::vector<driver::Call>{driver::BlitTiledBackground{100, -300, image}});
    CHECK(drained(list_of({wh::renderer::TiledBackground{
                      .depth = raw(0x1000000), .image = image, .screen_anchored = true}}),
                  camera) == std::vector<driver::Call>{driver::BlitTiledBackground{0, -150, image}});
    CHECK(drained(list_of({wh::renderer::TiledBackground{.depth = REFUSED_DEPTH}})).empty());
    CHECK(wh::renderer::drain(list_of({wh::renderer::TiledBackground{.depth = FAULTING_DEPTH}}), {}) ==
          std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
}

TEST_CASE("the landscape is drawn from its projected position in grid mode 1", "[drain]") {
    const Camera camera{.x = pixels(960), .y = pixels(348)};
    CHECK(drained(list_of({wh::renderer::Landscape{.x = pixels(0), .y = pixels(0), .max_height = 600}}), camera) ==
          std::vector<driver::Call>{driver::BlitLandscape{pixels(-960), pixels(-348), 600, 1}});
}

TEST_CASE("a fault stops the drain where WA.exe stops", "[drain]") {
    // The sprite is drawn after the sky (smaller key), so the fault comes first.
    const DrawList list =
        list_of({wh::renderer::WorldSprite{.key = SortKey{1}}, wh::renderer::TiledBackground{.depth = FAULTING_DEPTH}});
    CHECK(wh::renderer::drain(list, {}) == std::unexpected(DrainError::DEPTH_DIVIDE_FAULT));
}
