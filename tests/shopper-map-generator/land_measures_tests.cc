// SPDX-License-Identifier: GPL-3.0-or-later
// Each measure on lands simple enough to work it out by hand.
#include <drawing/canvas.hh>
#include <measures/land_measures.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using wh::shopper_map_generator::Canvas;
using wh::shopper_map_generator::LandMeasures;
using wh::shopper_map_generator::MAP_HEIGHT;
using wh::shopper_map_generator::MAP_WIDTH;
using wh::shopper_map_generator::Measure;
using wh::shopper_map_generator::Paint;
using wh::shopper_map_generator::Share;

namespace {

// The measure in 1/1000.
std::int64_t thousandths(const LandMeasures& measures, Measure measure) {
    const Share share = measures.of(measure);
    return share.part * 1000 / share.whole;
}

// A closed box, 20 pixels thick.
Canvas framed() {
    Canvas canvas;
    canvas.rect(0, 0, MAP_WIDTH, MAP_HEIGHT);
    canvas.rect(20, 20, MAP_WIDTH - 20, MAP_HEIGHT - 20, Paint::AIR);
    return canvas;
}

}  // namespace

TEST_CASE("an empty map measures as nothing", "[land_measures]") {
    const LandMeasures measures(Canvas().land());
    CHECK(measures.of(Measure::LAND).part == 0);
    CHECK(measures.of(Measure::OUTLINE).part == 0);
    CHECK(measures.of(Measure::STRAIGHT_EDGES).part == 0);
    CHECK(measures.of(Measure::ROOF).part == 0);
    CHECK(measures.of(Measure::LEDGES).part == 0);
    CHECK(measures.of(Measure::NOOKS).part == 0);
    CHECK(measures.of(Measure::ROPE).part == 0);
    CHECK(measures.of(Measure::SHUT_IN).part == 0);
    CHECK(measures.of(Measure::MIDDLE_TOP).part == 0);
    CHECK(thousandths(measures, Measure::OVER_WATER) == 1000);
    CHECK(thousandths(measures, Measure::SKY) == (960 - 192) * 1000 / 1920);
}

TEST_CASE("a map that is all land has no open air to measure", "[land_measures]") {
    Canvas canvas;
    canvas.rect(0, 0, MAP_WIDTH, MAP_HEIGHT);
    const LandMeasures measures(canvas.land());
    CHECK(thousandths(measures, Measure::LAND) == 1000);
    CHECK(measures.of(Measure::ROPE).part == 0);
    CHECK(measures.of(Measure::ROPE).whole == 1);
    CHECK(measures.of(Measure::OVER_WATER).part == 0);
    CHECK(measures.of(Measure::SKY).part == 0);
}

TEST_CASE("a closed box has its whole frame", "[land_measures]") {
    const LandMeasures measures(framed().land());
    CHECK(thousandths(measures, Measure::ROOF) == 1000);
    CHECK(thousandths(measures, Measure::FLOOR) == 1000);
    CHECK(thousandths(measures, Measure::LEFT_WALL) == 1000);
    CHECK(thousandths(measures, Measure::RIGHT_WALL) == 1000);
    CHECK(measures.of(Measure::OUTLINE).part == std::int64_t{2} * (1880 + 656));
    CHECK(thousandths(measures, Measure::STRAIGHT_EDGES) == 1000);
    CHECK(measures.of(Measure::OVER_WATER).part == 0);
    CHECK(measures.of(Measure::LEDGES).part == 1);
    CHECK(thousandths(measures, Measure::BUSIEST_LEDGES) == 1000);
    CHECK(measures.of(Measure::UPPER_THIRD).part == 0);
    CHECK(thousandths(measures, Measure::LOWER_THIRD) == 1000);
    CHECK(measures.of(Measure::SHUT_IN).part == 0);
}

TEST_CASE("each side of the frame is measured on its own", "[land_measures]") {
    Canvas canvas;
    canvas.rect(0, 0, 960, 10);
    canvas.rect(0, 0, 10, 348);
    canvas.rect(1440, MAP_HEIGHT - 10, MAP_WIDTH, MAP_HEIGHT);
    const LandMeasures measures(canvas.land());
    CHECK(thousandths(measures, Measure::ROOF) == 500);
    CHECK(thousandths(measures, Measure::FLOOR) == 250);
    CHECK(thousandths(measures, Measure::LEFT_WALL) == 500);
    CHECK(measures.of(Measure::RIGHT_WALL).part == 10);
}

TEST_CASE("only long stretches of an edge are straight", "[land_measures]") {
    Canvas canvas;
    canvas.rect(100, 100, 123, 200);
    const LandMeasures measures(canvas.land());
    CHECK(measures.of(Measure::OUTLINE).part == std::int64_t{2} * (23 + 100));
    CHECK(measures.of(Measure::STRAIGHT_EDGES).part == 200);
    // An edge that runs along the map's own ends there.
    Canvas across;
    across.rect(0, 300, MAP_WIDTH, 320);
    CHECK(LandMeasures(across.land()).of(Measure::STRAIGHT_EDGES).part == std::int64_t{2} * MAP_WIDTH);
}

TEST_CASE("the rope reaches a low roof and no high one", "[land_measures]") {
    Canvas low;
    low.rect(0, 0, MAP_WIDTH, 300);
    CHECK(thousandths(LandMeasures(low.land()), Measure::ROPE) == 1000);
    // From the lower part of the map the roof is out of reach.
    Canvas high;
    high.rect(0, 0, MAP_WIDTH, 8);
    const std::int64_t reached = thousandths(LandMeasures(high.land()), Measure::ROPE);
    CHECK(reached > 550);
    CHECK(reached < 650);
}

TEST_CASE("a hiding place has a roof and a wall", "[land_measures]") {
    Canvas canvas = framed();
    const std::int64_t corners = LandMeasures(canvas.land()).of(Measure::NOOKS).part;
    CHECK(corners == 0);
    // A roof on its own hides nobody.
    canvas.rect(800, 600, 1000, 610);
    CHECK(LandMeasures(canvas.land()).of(Measure::NOOKS).part == 0);
    // With a wall in the middle there is a place on each side of it.
    canvas.rect(890, 600, 910, MAP_HEIGHT);
    CHECK(LandMeasures(canvas.land()).of(Measure::NOOKS).part == 2);
}

TEST_CASE("crates in a sealed room are shut in", "[land_measures]") {
    Canvas canvas = framed();
    canvas.rect(300, 400, 600, MAP_HEIGHT);
    canvas.rect(320, 420, 580, 640, Paint::AIR);
    const LandMeasures measures(canvas.land());
    CHECK(measures.of(Measure::SHUT_IN).part == std::int64_t{260 - 23} * (220 - 28));
    // A door lets them out.
    canvas.rect(290, 600, 330, 640, Paint::AIR);
    CHECK(LandMeasures(canvas.land()).of(Measure::SHUT_IN).part == 0);
}

TEST_CASE("a wall that leaves a worm no way under the border shuts half the map in", "[land_measures]") {
    // The border takes the top 8 rows, and a worm is 16 high.
    const auto walled = [](std::int32_t top) {
        Canvas canvas = framed();
        canvas.rect(0, 0, MAP_WIDTH, 100, Paint::AIR);
        canvas.rect(950, top, 970, MAP_HEIGHT);
        return LandMeasures(canvas.land());
    };
    CHECK(walled(0).of(Measure::SHUT_IN).part == 0);
    CHECK(walled(23).of(Measure::SHUT_IN).part == 0);
    CHECK(walled(24).of(Measure::SHUT_IN_BORDER).part == 0);
    const LandMeasures closed = walled(23);
    CHECK(thousandths(closed, Measure::SHUT_IN_BORDER) > 450);
    CHECK(thousandths(closed, Measure::SHUT_IN_BORDER) <= 500);
}

TEST_CASE("the fifth of the map with the fewest crates is found", "[land_measures]") {
    Canvas canvas = framed();
    CHECK(thousandths(LandMeasures(canvas.land()), Measure::EMPTIEST_FIFTH) > 180);
    canvas.rect(0, 0, 384, MAP_HEIGHT);
    CHECK(LandMeasures(canvas.land()).of(Measure::EMPTIEST_FIFTH).part == 0);
}

TEST_CASE("the thing in the middle is measured with the open air beside it", "[land_measures]") {
    Canvas canvas;
    canvas.rect(900, 96, 1020, MAP_HEIGHT);
    canvas.rect(0, 0, 200, MAP_HEIGHT);
    canvas.rect(1620, 0, MAP_WIDTH, MAP_HEIGHT);
    const LandMeasures measures(canvas.land());
    CHECK(measures.of(Measure::MIDDLE_TOP).part == 600);
    CHECK(measures.of(Measure::MIDDLE).part == 600);
    // The right corner reaches further in than the left one.
    CHECK(measures.of(Measure::SKY).part == 1620 - 960 - 192);
    CHECK(measures.of(Measure::BESIDE).part == 1620 - 1020);
}

TEST_CASE("the sky begins where the middle thing's own top ends", "[land_measures]") {
    Canvas canvas;
    canvas.rect(700, 0, 1220, 60);
    CHECK(LandMeasures(canvas.land()).of(Measure::SKY).part == 700);
}
