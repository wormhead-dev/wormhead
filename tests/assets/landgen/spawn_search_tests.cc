// SPDX-License-Identifier: GPL-3.0-or-later
// The land generator's spawn points: the surface search, the girder
// fallback, the sort and the failures.
#include <landgen/generator.hh>
#include <landgen/picture_ops.hh>
#include <landgen/spawn_search.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

using wh::assets::Image;
using wh::assets::LandPoint;
using wh::assets::landgen::blank_picture;
using wh::assets::landgen::build_mask_from_art;
using wh::assets::landgen::Cell;
using wh::assets::landgen::classify_cells;
using wh::assets::landgen::Generator;
using wh::assets::landgen::place_spawn_points;
using wh::assets::landgen::set_pixel;
using wh::assets::landgen::SpawnSearchError;

namespace {

constexpr std::uint8_t LAND_COLOUR = 5;
constexpr std::uint8_t GIRDER_INDEX = 9;
constexpr std::uint8_t GIRDER_COLOUR = 7;

// A width x height land, solid from `ground` down,
// the masks and cells as the island leaves them, with grass and a girder.
struct Land {
    Generator generator;
    Image grass = blank_picture(8, 136, 4);
    Image girder = blank_picture(8, 64, 8);
};

void make_land(Land& land, std::uint16_t width, std::uint16_t height, std::int32_t ground) {
    Generator& generator = land.generator;
    generator.width = width;
    generator.height = height;
    generator.art = blank_picture(8, width, height);

    for (std::int32_t y = ground; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            set_pixel(generator.art, x, y, LAND_COLOUR);
        }
    }

    generator.collision = blank_picture(1, width, height);
    generator.display = blank_picture(1, width, height);
    build_mask_from_art(generator, generator.display);
    build_mask_from_art(generator, generator.collision);
    generator.cells = blank_picture(8, static_cast<std::uint16_t>(width / 8), static_cast<std::uint16_t>(height / 8));
    classify_cells(generator, 0, 0, width / 8, height / 8);
    set_pixel(land.grass, 128, 0, GIRDER_COLOUR);

    for (std::int32_t y = 0; y < 8; ++y) {
        for (std::int32_t x = 0; x < 64; ++x) {
            set_pixel(land.girder, x, y, GIRDER_INDEX);
        }
    }

    generator.grass = &land.grass;
    generator.bridge = &land.girder;
}

std::uint32_t lcg(std::uint32_t& state) {
    state = state * 1664525u + 1013904223u;
    return state;
}

}  // namespace

TEST_CASE("surface points sit 20 pixels into the first free spot above the ground", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 300);
    const auto points = place_spawn_points(land.generator, 0, 2);
    REQUIRE(points);
    // Seed 0: the first column is (0x3C6E + 9 - 20) % 560 + 20 = 359, found at
    // y = 240 (ground at 300); the next free column after its reserved cells
    // is 440.
    CHECK(*points == std::vector<LandPoint>{{.x = 379, .y = 260}, {.x = 460, .y = 260}});
    CHECK(land.generator.cells.pixel(41, 26) == std::to_underlying(Cell::RESERVED));
    CHECK(land.generator.cells.pixel(40, 26) == std::to_underlying(Cell::EMPTY));
}

TEST_CASE("the search goes up from half the water line when the way down is taken", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 100);
    const auto points = place_spawn_points(land.generator, 0, 1);
    REQUIRE(points);
    // Down from 200 every area is in solid land; up, y = 56 is the first
    // whose 48 x 48 area is clear of the partial cell at row 12.
    CHECK(*points == std::vector<LandPoint>{{.x = 379, .y = 76}});
}

TEST_CASE("a limit of 0 finds nothing, even with a quota", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 300);
    const auto points = place_spawn_points(land.generator, 5, 0);
    REQUIRE(points);
    CHECK(points->empty());
    CHECK(land.generator.random == 0x3C6EF35Fu);
}

TEST_CASE("with the surface taken, girder points fill the quota from the generator's draws", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 400);  // no ground at all
    const auto points = place_spawn_points(land.generator, 2, 32);
    REQUIRE(points);
    REQUIRE(points->size() == 2);

    // One draw for the surface search's first column, then two per spot,
    // each the low 16 bits modulo (640 - 130) and (400 - 130), plus 65.
    std::uint32_t state = 0;
    lcg(state);
    std::vector<LandPoint> expected;
    while (expected.size() < 2) {
        const std::int32_t x = static_cast<std::int32_t>((lcg(state) & 0xFFFF) % 510) + 65;
        const std::int32_t y = static_cast<std::int32_t>((lcg(state) & 0xFFFF) % 270) + 65;
        const bool far = std::ranges::all_of(expected, [&](const LandPoint& point) {
            return (x - point.x) * (x - point.x) + (y - point.y) * (y - point.y) >= 0x4204;
        });

        if (far) {
            expected.push_back({.x = x, .y = y});
        }
    }

    std::ranges::sort(expected, {}, &LandPoint::x);
    CHECK(*points == expected);

    for (const LandPoint& point : *points) {
        CHECK(land.generator.collision.pixel(point.x, point.y + 24) == 1);
        CHECK(land.generator.art.pixel(point.x, point.y + 24) == GIRDER_INDEX);
        CHECK(land.generator.art.pixel(point.x, point.y) == 0);
    }
}

TEST_CASE("girder sites are carved out of the land with a ring in the girder colour", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 100);
    const auto points = place_spawn_points(land.generator, 32, 32);
    REQUIRE(points);
    CHECK(points->size() < 32);  // the spots run out before the quota
    for (std::size_t index = 1; index < points->size(); ++index) {
        CHECK((*points)[index - 1].x <= (*points)[index].x);
    }

    const Generator& generator = land.generator;
    bool carved = false;
    bool ringed = false;

    for (const LandPoint& point : *points) {
        if (point.y < 150) {
            continue;  // a surface point
        }

        carved =
            carved || (generator.art.pixel(point.x, point.y) == 0 && generator.collision.pixel(point.x, point.y) == 0 &&
                       generator.display.pixel(point.x, point.y) == 0);
        ringed = ringed || generator.art.pixel(point.x - 53, point.y) == GIRDER_COLOUR;
    }

    CHECK(carved);
    CHECK(ringed);
}

TEST_CASE("no girder spot fits a map too narrow or too wet", "[landgen]") {
    Land narrow;
    make_land(narrow, 128, 400, 400);
    const auto none = place_spawn_points(narrow.generator, 3, 32);
    REQUIRE(none);
    CHECK(none->empty());

    Land wet;
    make_land(wet, 640, 400, 400);
    wet.generator.water_percent = 100;
    const auto drowned = place_spawn_points(wet.generator, 3, 32);
    REQUIRE(drowned);
    CHECK(drowned->empty());
}

TEST_CASE("a girder point needs the grass and the girder pictures", "[landgen]") {
    Land land;
    make_land(land, 640, 400, 400);
    land.generator.grass = nullptr;
    const auto no_grass = place_spawn_points(land.generator, 1, 32);
    REQUIRE_FALSE(no_grass);
    CHECK(no_grass.error() == SpawnSearchError::GRASS_MISSING);

    Land other;
    make_land(other, 640, 400, 400);
    other.generator.bridge = nullptr;
    const auto no_girder = place_spawn_points(other.generator, 1, 32);
    REQUIRE_FALSE(no_girder);
    CHECK(no_girder.error() == SpawnSearchError::GIRDER_MISSING);
}

TEST_CASE("the surface search past the collision mask is refused", "[landgen]") {
    Land shallow;
    make_land(shallow, 640, 64, 64);  // the way up starts at row 32 + 60
    const auto low = place_spawn_points(shallow.generator, 0, 32);
    REQUIRE_FALSE(low);
    CHECK(low.error() == SpawnSearchError::OUTSIDE_MASK);

    Land sunk;
    make_land(sunk, 640, 400, 400);
    sunk.generator.water_percent = -20;  // the way down runs past the last row
    const auto deep = place_spawn_points(sunk.generator, 0, 32);
    REQUIRE_FALSE(deep);
    CHECK(deep.error() == SpawnSearchError::OUTSIDE_MASK);

    Land flooded;
    make_land(flooded, 640, 400, 400);
    flooded.generator.water_percent = -100;  // half the water line and 60 above it both past the last row
    const auto high = place_spawn_points(flooded.generator, 0, 32);
    REQUIRE_FALSE(high);
    CHECK(high.error() == SpawnSearchError::OUTSIDE_MASK);
}
