// SPDX-License-Identifier: GPL-3.0-or-later
// Where crates land, and the ledges they land on.
#include <drawing/canvas.hh>
#include <measures/crate_landings.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <vector>

using wh::shopper_map_generator::Canvas;
using wh::shopper_map_generator::CrateLandings;
using wh::shopper_map_generator::crates_by_ledge;
using wh::shopper_map_generator::find_crate_landings;
using wh::shopper_map_generator::MAP_HEIGHT;
using wh::shopper_map_generator::MAP_WIDTH;

namespace {

// A crate's box has this many places across the map, and down to the bottom.
constexpr std::int64_t ACROSS = 1920 - 24 + 1;
constexpr std::int64_t DOWN = 696 - 29 + 1;

}  // namespace

TEST_CASE("no crate lands on a map without land", "[crate_landings]") {
    const CrateLandings landings = find_crate_landings(Canvas().land());
    CHECK(landings.spots.empty());
    CHECK(landings.crates == 0);
    CHECK(landings.over_water == ACROSS * DOWN);
    CHECK(crates_by_ledge(landings).empty());
}

TEST_CASE("a spot gets a crate for each free place above it", "[crate_landings]") {
    Canvas canvas;
    canvas.rect(0, 600, MAP_WIDTH, MAP_HEIGHT);
    const CrateLandings landings = find_crate_landings(canvas.land());
    REQUIRE(landings.spots.size() == ACROSS);
    CHECK(landings.spots.front().x == 12);
    CHECK(landings.spots.front().y == 600);
    CHECK(landings.spots.front().crates == 600 - 29 + 1);
    CHECK(landings.crates == ACROSS * (600 - 29 + 1));
    CHECK(landings.over_water == 0);
    CHECK(crates_by_ledge(landings) == std::vector<std::int64_t>{landings.crates});
}

TEST_CASE("a shelf takes the crates from the ground below it", "[crate_landings]") {
    Canvas canvas;
    canvas.rect(0, 600, MAP_WIDTH, MAP_HEIGHT);
    canvas.rect(500, 300, 900, 320);
    const CrateLandings landings = find_crate_landings(canvas.land());
    const std::vector<std::int64_t> ledges = crates_by_ledge(landings);
    // The ground is one ledge below the shelf too, and the shelf another.
    REQUIRE(ledges.size() == 2);
    CHECK(ledges[1] == std::int64_t{400 + 23} * (300 - 29 + 1));
    CHECK(ledges[0] + ledges[1] == landings.crates);
}

TEST_CASE("ground is one ledge over a low step and two over a high one", "[crate_landings]") {
    Canvas low;
    low.rect(0, 600, 1000, MAP_HEIGHT);
    low.rect(1000, 594, MAP_WIDTH, MAP_HEIGHT);
    CHECK(crates_by_ledge(find_crate_landings(low.land())).size() == 1);
    Canvas high;
    high.rect(0, 600, 1000, MAP_HEIGHT);
    high.rect(1000, 593, MAP_WIDTH, MAP_HEIGHT);
    CHECK(crates_by_ledge(find_crate_landings(high.land())).size() == 2);
}

TEST_CASE("water between two islands makes them two ledges", "[crate_landings]") {
    Canvas canvas;
    canvas.rect(100, 600, 200, MAP_HEIGHT);
    canvas.rect(300, 600, 500, MAP_HEIGHT);
    const CrateLandings landings = find_crate_landings(canvas.land());
    const std::vector<std::int64_t> ledges = crates_by_ledge(landings);
    REQUIRE(ledges.size() == 2);
    CHECK(ledges[0] > ledges[1]);
    CHECK(landings.over_water > 0);
}
