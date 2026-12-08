// SPDX-License-Identifier: GPL-3.0-or-later
// wh::math::Lcg and MatchRandom: the step, the frame addend and determinism.
#include <wh/math/random.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::math::Lcg;
using wh::math::MatchRandom;

TEST_CASE("the plain step", "[random]") {
    Lcg random;
    CHECK(random.next() == 1013904223u);
    CHECK(random.next() == 1664525u * 1013904223u + 1013904223u);
    CHECK(random.state() == 1664525u * 1013904223u + 1013904223u);
    CHECK(Lcg(7) == Lcg(7));
}

TEST_CASE("the match generator adds the frame before the step", "[random]") {
    MatchRandom random(100);
    CHECK(random.next(5) == 1664525u * 105u + 1013904223u);
    const std::uint32_t after = random.state();
    CHECK(random.next(0) == 1664525u * after + 1013904223u);

    // The same state draws differently on another frame.
    MatchRandom first(42);
    MatchRandom second(42);
    CHECK(first.next(1) != second.next(2));
}

TEST_CASE("generators are values: copies draw the same sequence", "[random]") {
    MatchRandom random(12345);
    random.next(3);
    MatchRandom copy = random;

    for (std::uint32_t frame = 0; frame < 100; ++frame) {
        CHECK(random.next(frame) == copy.next(frame));
    }

    CHECK(random == copy);
}
