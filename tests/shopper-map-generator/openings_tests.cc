// SPDX-License-Identifier: GPL-3.0-or-later
// The gaps in a map's frame.
#include <drawing/openings.hh>

#include <wh/math/random_source.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <set>
#include <vector>

using wh::math::RandomSource;
using wh::shopper_map_generator::floor_hole_width;
using wh::shopper_map_generator::gaps_in;
using wh::shopper_map_generator::Stretch;

TEST_CASE("a frame with no gaps draws nothing", "[openings]") {
    RandomSource random(1);
    CHECK(gaps_in(random, {0, 1000}, {.count = 0, .narrowest = 20, .widest = 40, .margin = 50}).empty());
    CHECK(random.next() == RandomSource(1).next());
}

TEST_CASE("gaps are in order, within their sizes and away from each other and the ends", "[openings]") {
    for (std::uint64_t seed = 0; seed < 200; ++seed) {
        RandomSource random(seed);
        const std::vector<Stretch> gaps =
            gaps_in(random, {100, 1000}, {.count = 3, .narrowest = 20, .widest = 40, .margin = 50});
        REQUIRE(gaps.size() == 3);
        std::int32_t last = 100;

        for (const Stretch& gap : gaps) {
            CHECK(gap.from >= last + 50);
            CHECK(gap.to - gap.from >= 20);
            CHECK(gap.to - gap.from <= 40);
            last = gap.to;
        }

        CHECK(last <= 950);
    }
}

TEST_CASE("gaps that do not fit are left out", "[openings]") {
    RandomSource random(4);
    CHECK(gaps_in(random, {0, 200}, {.count = 3, .narrowest = 40, .widest = 40, .margin = 60}).size() == 1);
}

TEST_CASE("most floor holes let a worm through but no crate", "[openings]") {
    RandomSource random(5);
    int small = 0;

    for (int draw = 0; draw < 1000; ++draw) {
        const std::int32_t width = floor_hole_width(random);
        CHECK(((width >= 16 && width <= 23) || (width >= 26 && width <= 40)));
        small += width <= 23 ? 1 : 0;
    }

    CHECK(small > 600);
    CHECK(small < 700);
}
