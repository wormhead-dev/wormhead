// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape and the spawn keys the match world takes from land.dat.
// The recordings' S2 checkpoints check both on
// WA.exe's own maps (match_world_tests.cc); these check the edges.
#include <wh/sim/setup/landscape_setup.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace wh::sim;
using namespace wh::sim::setup;
using Bytes = std::vector<std::uint8_t>;

namespace {

// A land of `rows` rows, `width` pixels wide, every byte 0xFF (stride 4).
LandFacts full_land(std::int32_t width, std::int32_t rows, std::uint32_t water_percent) {
    LandFacts land;
    land.width = width;
    land.height = rows;
    land.water_bottom_percent = water_percent;
    land.collision = {
        .width = width, .height = rows, .stride = 4, .rows = Bytes(4 * static_cast<std::size_t>(rows), 0xFF)};
    return land;
}

Bytes row_of(const Landscape& landscape, std::size_t row) {
    const auto begin = landscape.mask.rows.begin() + static_cast<std::ptrdiff_t>(row * landscape.mask.stride);
    return {begin, begin + static_cast<std::ptrdiff_t>(landscape.mask.stride)};
}

}  // namespace

TEST_CASE("the landscape clears the mask from the water line down, the padding left alone", "[setup]") {
    // 10 rows, 10 % water: the line is row 9. 12 pixels: one byte and four
    // bits of the second.
    const Landscape landscape = landscape_from_land(full_land(12, 10, 10));
    CHECK(row_of(landscape, 8) == Bytes{0xFF, 0xFF, 0xFF, 0xFF});
    CHECK(row_of(landscape, 9) == Bytes{0x00, 0xF0, 0xFF, 0xFF});
    CHECK(landscape.clip_left == 0);
    CHECK(landscape.clip_top == 0);
    CHECK(landscape.clip_right == 12);
    CHECK(landscape.clip_bottom == 10);
    CHECK_FALSE(landscape.indestructible);
}

TEST_CASE("byte-aligned columns clear whole bytes", "[setup]") {
    const Landscape landscape = landscape_from_land(full_land(16, 4, 50));
    CHECK(row_of(landscape, 1) == Bytes{0xFF, 0xFF, 0xFF, 0xFF});
    CHECK(row_of(landscape, 2) == Bytes{0x00, 0x00, 0xFF, 0xFF});
    CHECK(row_of(landscape, 3) == Bytes{0x00, 0x00, 0xFF, 0xFF});
}

TEST_CASE("no water leaves the mask as land.dat has it", "[setup]") {
    const LandFacts land = full_land(16, 4, 0);
    CHECK(landscape_from_land(land).mask == land.collision);
}

TEST_CASE("the water line truncates towards zero, and above 100 % the clear starts at the top", "[setup]") {
    // 7 * 85 / 100 = 5.95: the line is row 5.
    const Landscape partial = landscape_from_land(full_land(8, 7, 15));
    CHECK(row_of(partial, 4) == Bytes{0xFF, 0xFF, 0xFF, 0xFF});
    CHECK(row_of(partial, 5) == Bytes{0x00, 0xFF, 0xFF, 0xFF});
    // A percent over 100 puts the line above the map: every row is cleared.
    const Landscape flooded = landscape_from_land(full_land(8, 3, 150));

    for (std::size_t row = 0; row < 3; ++row) {
        CHECK(row_of(flooded, row) == Bytes{0x00, 0xFF, 0xFF, 0xFF});
    }
}

TEST_CASE("the clear is clipped to the mask when the art is larger", "[setup]") {
    LandFacts land = full_land(8, 4, 50);
    land.width = 64;
    land.height = 6;  // the line is row 3 of the art; the mask has 4 rows
    const Landscape landscape = landscape_from_land(land);
    CHECK(row_of(landscape, 2) == Bytes{0xFF, 0xFF, 0xFF, 0xFF});
    CHECK(row_of(landscape, 3) == Bytes{0x00, 0xFF, 0xFF, 0xFF});
    CHECK(landscape.clip_right == 64);
    CHECK(landscape.clip_bottom == 6);
}

TEST_CASE("a land without width or height clears nothing", "[setup]") {
    LandFacts land = full_land(8, 2, 100);
    land.width = 0;
    CHECK(landscape_from_land(land).mask == land.collision);
    land = full_land(8, 2, 100);
    land.collision.width = 0;
    CHECK(landscape_from_land(land).mask == land.collision);
    land = full_land(8, 2, 100);
    land.height = -4;  // a negative bottom: no row
    CHECK(landscape_from_land(land).mask == land.collision);
}

TEST_CASE("spawn points become keys x << 16 + y in land.dat's order, each once", "[setup]") {
    const std::vector<LandFacts::SpawnPoint> points{
        {.x = 3, .y = 4}, {.x = 1, .y = -1}, {.x = 3, .y = 4}, {.x = -2, .y = 7}};
    const SpawnKeys keys = spawn_keys_from_land(points);
    CHECK(keys.entries == std::vector<SpawnKey>{{.key = 0x30004, .weight = 1},
                                                {.key = 0xFFFF, .weight = 1},
                                                {.key = static_cast<std::int32_t>(0xFFFE0007u), .weight = 1}});
    CHECK(spawn_keys_from_land({}).entries.empty());
}
