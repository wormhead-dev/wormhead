// SPDX-License-Identifier: GPL-3.0-or-later
// Drawing on the land and asking what is there.
#include <drawing/canvas.hh>
#include <drawing/floor_divide.hh>
#include <drawing/mask.hh>
#include <land_drawing.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using wh::shopper_map_generator::Box;
using wh::shopper_map_generator::Canvas;
using wh::shopper_map_generator::floor_divide;
using wh::shopper_map_generator::MAP_HEIGHT;
using wh::shopper_map_generator::MAP_WIDTH;
using wh::shopper_map_generator::Mask;
using wh::shopper_map_generator::Paint;
using wh::shopper_map_generator::testing::rows_of;
using Rows = std::vector<std::string>;

namespace {

std::int64_t land_pixels(const Canvas& canvas) { return std::ranges::count(canvas.land().cells(), std::uint8_t{1}); }

}  // namespace

TEST_CASE("a division rounds down on both sides of 0", "[canvas]") {
    CHECK(floor_divide(7, 2) == 3);
    CHECK(floor_divide(-7, 2) == -4);
    CHECK(floor_divide(-8, 2) == -4);
    CHECK(floor_divide(0, 3) == 0);
}

TEST_CASE("a new canvas is all air", "[canvas]") {
    const Canvas canvas;
    CHECK(canvas.land().width() == 1920);
    CHECK(canvas.land().height() == 696);
    CHECK(canvas.is_free(0, 0, MAP_WIDTH, MAP_HEIGHT));
}

TEST_CASE("a box is the same from any two opposite corners", "[canvas]") {
    Canvas canvas;
    canvas.rect(3, 3, 1, 1);
    const Rows expected{".....", ".##..", ".##..", "....."};
    CHECK(rows_of(canvas.land(), 0, 0, 5, 4) == expected);
    canvas.rect(1, 3, 2, 2, Paint::AIR);
    CHECK_FALSE(canvas.land().at(1, 2));
    CHECK(land_pixels(canvas) == 3);
}

TEST_CASE("what lies off the map is not drawn", "[canvas]") {
    Canvas canvas;
    canvas.rect(-10, -10, 2, 2);
    CHECK(land_pixels(canvas) == 4);
    canvas.rect(MAP_WIDTH - 1, MAP_HEIGHT - 1, MAP_WIDTH + 5, MAP_HEIGHT + 5);
    CHECK(land_pixels(canvas) == 5);
    canvas.rect(-20, 5, -10, 9);
    canvas.rect(MAP_WIDTH + 10, 5, MAP_WIDTH + 20, 9);
    CHECK(land_pixels(canvas) == 5);
    canvas.polygon({{100, -5}, {104, -5}, {104, 1}, {100, 1}});
    canvas.polygon({{200, MAP_HEIGHT - 1}, {204, MAP_HEIGHT - 1}, {204, MAP_HEIGHT + 4}, {200, MAP_HEIGHT + 4}});
    CHECK(land_pixels(canvas) == 5 + 10 + 5);
}

TEST_CASE("a polygon takes its outline in", "[canvas]") {
    Canvas canvas;
    canvas.polygon({{1, 1}, {5, 1}, {3, 3}});
    const Rows expected{".......", ".#####.", "..###..", "...#...", "......."};
    CHECK(rows_of(canvas.land(), 0, 0, 7, 5) == expected);
    canvas.polygon({{1, 1}, {5, 1}, {3, 3}}, Paint::AIR);
    CHECK(land_pixels(canvas) == 0);
}

TEST_CASE("a polygon is the same wherever it is and whichever way it goes round", "[canvas]") {
    Canvas near;
    near.polygon({{0, 0}, {9, 4}, {2, 7}});
    Canvas far;
    far.polygon({{502, 307}, {509, 304}, {500, 300}});
    CHECK(rows_of(near.land(), 0, 0, 12, 9) == rows_of(far.land(), 500, 300, 12, 9));
}

TEST_CASE("a hollow polygon stays hollow", "[canvas]") {
    Canvas canvas;
    canvas.polygon({{0, 0}, {6, 0}, {6, 4}, {4, 4}, {4, 2}, {2, 2}, {2, 4}, {0, 4}});
    const Rows expected{"#######", "#######", "#######", "###.###", "###.###"};
    CHECK(rows_of(canvas.land(), 0, 0, 7, 5) == expected);
}

TEST_CASE("a disc is round and has its middle in the middle", "[canvas]") {
    Canvas canvas;
    canvas.disc(3, 3, 2);
    const Rows expected{".......", "...#...", "..###..", ".#####.", "..###..", "...#...", "......."};
    CHECK(rows_of(canvas.land(), 0, 0, 7, 7) == expected);
}

TEST_CASE("a box is free without land and filled without air", "[canvas]") {
    Canvas canvas;
    canvas.rect(10, 10, 20, 20);
    CHECK(canvas.is_free(0, 0, 10, 10));
    CHECK_FALSE(canvas.is_free(0, 0, 11, 11));
    CHECK(canvas.is_filled(20, 20, 10, 10));
    CHECK_FALSE(canvas.is_filled(9, 10, 20, 20));
}

TEST_CASE("a box off the map is neither free nor filled", "[canvas]") {
    Canvas canvas;
    CHECK_FALSE(canvas.is_free(-1, 0, 5, 5));
    CHECK_FALSE(canvas.is_free(0, -1, 5, 5));
    CHECK_FALSE(canvas.is_free(MAP_WIDTH - 5, 0, MAP_WIDTH + 1, 5));
    CHECK_FALSE(canvas.is_free(0, MAP_HEIGHT - 5, 5, MAP_HEIGHT + 1));
    canvas.rect(0, 0, 5, 5);
    CHECK_FALSE(canvas.is_filled(-1, 0, 5, 5));
}

TEST_CASE("the open air is free for nothing until it is given back", "[canvas]") {
    Canvas canvas;
    canvas.keep_open(Box{100, 100, 200, 200});
    CHECK_FALSE(canvas.is_free(150, 150, 160, 160));
    CHECK_FALSE(canvas.is_free(90, 90, 101, 101));
    CHECK(canvas.is_free(90, 100, 100, 200));
    CHECK(canvas.is_free(200, 100, 210, 200));
    CHECK(canvas.is_free(100, 90, 200, 100));
    CHECK(canvas.is_free(100, 200, 200, 210));
    canvas.keep_open(std::nullopt);
    CHECK(canvas.is_free(150, 150, 160, 160));
}

TEST_CASE("the land below is the first row that has any", "[canvas]") {
    Canvas canvas;
    canvas.rect(5, 50, 6, 60);
    CHECK(canvas.land_below(0, 10, 0) == 50);
    CHECK(canvas.land_below(0, 10, 55) == 55);
    CHECK(canvas.land_below(0, 5, 0) == std::nullopt);
}

TEST_CASE("a canvas can start from another land", "[canvas]") {
    Mask land(MAP_WIDTH, MAP_HEIGHT);
    land.set(7, 8);
    const Canvas canvas(land);
    CHECK(canvas.is_filled(7, 8, 8, 9));
    CHECK(land_pixels(canvas) == 1);
}
