// SPDX-License-Identifier: GPL-3.0-or-later
// Where a worm fits on a land, and what hangs together.
#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <land_drawing.hh>
#include <measures/land_regions.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::shopper_map_generator::Canvas;
using wh::shopper_map_generator::close_narrow_gaps;
using wh::shopper_map_generator::fill_pockets;
using wh::shopper_map_generator::MAP_HEIGHT;
using wh::shopper_map_generator::MAP_WIDTH;
using wh::shopper_map_generator::Mask;
using wh::shopper_map_generator::Neighbours;
using wh::shopper_map_generator::Paint;
using wh::shopper_map_generator::places_for;
using wh::shopper_map_generator::Regions;
using wh::shopper_map_generator::testing::land_from;

TEST_CASE("a gap too narrow for a worm is closed and a wider one is not", "[land_regions]") {
    Canvas canvas;
    canvas.rect(100, 100, 300, 200);
    canvas.rect(140, 100, 148, 200, Paint::AIR);
    canvas.rect(200, 100, 209, 200, Paint::AIR);
    const Mask closed = close_narrow_gaps(canvas.land());
    CHECK(closed.at(144, 150));
    CHECK_FALSE(closed.at(204, 150));
    CHECK(closed.at(100, 100));
    CHECK_FALSE(closed.at(99, 100));
    CHECK_FALSE(closed.at(100, 99));
}

TEST_CASE("the map's edge does not count as land", "[land_regions]") {
    Canvas canvas;
    canvas.rect(4, 100, 20, 200);
    const Mask closed = close_narrow_gaps(canvas.land());
    CHECK_FALSE(closed.at(3, 150));
    CHECK(closed.at(4, 150));
}

TEST_CASE("a box has a place wherever it touches no land", "[land_regions]") {
    const Mask land = land_from({"....", "...#", "....", "...."});
    const Mask places = places_for(land, {.width = 2, .height = 3});
    CHECK(places.width() == 3);
    CHECK(places.height() == 2);
    CHECK(places.at(0, 0));
    CHECK(places.at(1, 0));
    CHECK_FALSE(places.at(2, 0));
    CHECK_FALSE(places.at(2, 1));
}

TEST_CASE("regions join over their sides, or over their corners too", "[land_regions]") {
    const Mask mask = land_from({"##..#", "...#.", "#...."});
    const Regions sides(mask, Neighbours::SIDES);
    CHECK(sides.count() == 4);
    CHECK(sides.at(0, 0) == 1);
    CHECK(sides.at(1, 0) == 1);
    CHECK(sides.at(2, 0) == 0);
    CHECK(sides.at(4, 0) == 2);
    CHECK(sides.at(3, 1) == 3);
    CHECK(sides.at(0, 2) == 4);
    const Regions corners(mask, Neighbours::SIDES_AND_CORNERS);
    CHECK(corners.count() == 3);
    CHECK(corners.at(3, 1) == corners.at(4, 0));
}

TEST_CASE("a region turns back on itself", "[land_regions]") {
    const Mask mask = land_from({"#.#", "#.#", "###"});
    CHECK(Regions(mask, Neighbours::SIDES).count() == 1);
}

TEST_CASE("a small room with no way out is filled and a large one is left", "[land_regions]") {
    Canvas canvas;
    canvas.rect(0, 300, MAP_WIDTH, MAP_HEIGHT);
    canvas.rect(100, 400, 130, 430, Paint::AIR);
    canvas.rect(300, 400, 400, 500, Paint::AIR);
    canvas.rect(600, 400, 608, 408, Paint::AIR);
    const Mask filled = fill_pockets(canvas.land());
    CHECK(filled.at(115, 415));
    CHECK_FALSE(filled.at(350, 450));
    // Nothing fits in there, so it does no harm.
    CHECK_FALSE(filled.at(604, 404));
    CHECK_FALSE(filled.at(500, 100));
}

TEST_CASE("the largest open space is never filled, however small", "[land_regions]") {
    Canvas canvas;
    canvas.rect(0, 0, MAP_WIDTH, MAP_HEIGHT);
    canvas.rect(100, 400, 130, 430, Paint::AIR);
    CHECK_FALSE(fill_pockets(canvas.land()).at(115, 415));
}
