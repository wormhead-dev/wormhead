// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's outline (landgen/outline.hh): the stepped lines, the
// subdivision, the preset outlines, the B-spline fill. The whole generator
// was checked against WA.exe's on 916 maps.
#include <landgen/generator.hh>
#include <landgen/outline.hh>
#include <landgen/picture_ops.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <span>
#include <vector>

using namespace wh::assets::landgen;

namespace {

constexpr std::int32_t ONE = 0x10000;

Point at(std::int32_t x, std::int32_t y) { return {x * ONE, y * ONE}; }

Generator generator(std::int32_t width, std::int32_t height) {
    Generator made;
    made.width = width;
    made.height = height;
    made.art = blank_picture(8, static_cast<std::uint16_t>(width), static_cast<std::uint16_t>(height));
    return made;
}

std::int32_t set_count(const Generator& made) {
    std::int32_t count = 0;

    for (std::int32_t y = 0; y < made.height; ++y) {
        for (std::int32_t x = 0; x < made.width; ++x) {
            count += made.art.pixel(x, y) != 0 ? 1 : 0;
        }
    }

    return count;
}

}  // namespace

TEST_CASE("a line steps its longer axis between pixel centres", "[landgen]") {
    Generator made = generator(64, 64);
    // Shallow, left to right: one pixel a column from 10 to 19.
    CHECK(trace_line(made, at(10, 5), at(20, 7), true, 3) == 0);
    CHECK(made.art.pixel(10, 5) == 3);
    CHECK(made.art.pixel(19, 7) == 3);
    CHECK(made.art.pixel(20, 7) == 0);
    CHECK(set_count(made) == 10);
    // Steep, bottom to top.
    CHECK(trace_line(made, at(40, 30), at(42, 10), true, 2) == 0);
    CHECK(made.art.pixel(40, 30) == 2);
    CHECK(set_count(made) == 30);
    // A line inside one pixel draws nothing.
    CHECK(trace_line(made, at(50, 50), {50 * ONE + 0x4000, 50 * ONE + 0x4000}, true, 9) == 0);
    CHECK(made.art.pixel(50, 50) == 0);
    // Testing sums what it crosses, also where the shorter axis moves on.
    CHECK(trace_line(made, at(10, 5), at(20, 7), false, 0) == 3 * 10);
    CHECK(trace_line(made, at(30, 40), at(10, 41), false, 0) == 0);
    CHECK(trace_line(made, at(41, 5), at(41, 35), false, 0) > 0);
    CHECK(trace_line(made, at(0, 60), at(1, 63), false, 0) == 0);
}

TEST_CASE("a segment shorter than the minimum goes onto the outline as it is", "[landgen]") {
    Generator made = generator(256, 128);
    subdivide(made, at(20, 20), at(40, 20), 64, 1);
    CHECK(made.outline == std::vector<Point>{at(20, 20)});
    // A zero-length segment too.
    subdivide(made, at(50, 50), at(50, 50), 1, 1);
    CHECK(made.outline.size() == 2);
}

TEST_CASE("the subdivision cuts at the midpoint, pushed by the complexity and the random state", "[landgen]") {
    // No complexity: every cut is the midpoint.
    Generator straight = generator(512, 256);
    subdivide(straight, at(32, 100), at(480, 100), 64, 0x12345678);
    REQUIRE(straight.outline.size() == 8);
    CHECK(straight.outline[0] == at(32, 100));
    CHECK(straight.outline[1] == at(88, 100));
    // With complexity the cuts move sideways and the line stays drawn.
    Generator rough = generator(512, 256);
    rough.complexity = {0x18000, 0x18000, 0x10000, 0x10000};
    subdivide(rough, at(32, 100), at(480, 100), 64, 0x12345678);
    CHECK(rough.outline.front() == at(32, 100));
    const bool moved = std::ranges::any_of(rough.outline, [](Point point) { return point.y != 100 * ONE; });
    CHECK(moved);
    CHECK(set_count(rough) > 400);
    // A cut pushed past the margin, or a midpoint outside it, stays put.
    Generator edge = generator(512, 256);
    edge.complexity = {0x400000, 0x400000, 0x10000, 0x10000};
    subdivide(edge, at(32, 20), at(480, 20), 64, 0x00000001);
    CHECK(edge.outline.front() == at(32, 20));
    Generator margin = generator(512, 256);
    margin.complexity = {0x18000, 0x18000, 0x10000, 0x10000};
    subdivide(margin, at(32, 10), at(480, 10), 64, 0x12345678);
    CHECK(std::ranges::all_of(margin.outline, [](Point point) { return point.y == 10 * ONE; }));
    // A cut whose new lines would cross land already drawn stays put.
    Generator crossing = generator(512, 256);
    crossing.complexity = {0x18000, 0x18000, 0x10000, 0x10000};

    for (std::int32_t x = 0; x < 512; ++x) {
        for (std::int32_t y = 40; y < 200; ++y) {
            if (y != 100) {
                set_pixel(crossing.art, x, y, 1);
            }
        }
    }

    subdivide(crossing, at(32, 100), at(480, 100), 64, 0x12345678);
    CHECK(std::ranges::all_of(crossing.outline, [](Point point) { return point.y == 100 * ONE; }));
    // A segment far longer than the map clamps the complexity's range.
    Generator long_one = generator(64, 256);
    long_one.complexity = {0x10000, 0x20000, 0x10000, 0x10000};
    subdivide(long_one, at(32, 20), at(32, 230), 64, 0x9);
    CHECK(long_one.outline.front() == at(32, 20));
}

TEST_CASE("the preset outlines are WA.exe's tables, picked by the variant's low bits", "[landgen]") {
    CHECK(preset_outline(false, 0).size() == 4);
    CHECK(preset_outline(false, 1).size() == 8);
    CHECK(preset_outline(false, 3).size() == 5);
    CHECK(preset_outline(false, 3)[2] == at(960, 739));
    CHECK(preset_outline(true, 1)[0] == at(-120, 43));
    CHECK(preset_outline(true, 2)[2] == at(1440, 696));
    CHECK(preset_outline(true, 7).data() == preset_outline(true, 3).data());
}

TEST_CASE("the B-spline weights are 1/6 of (1-t)^3, 3t^3-6t^2+4, -3t^3+3t^2+3t+1 and t^3", "[landgen]") {
    const std::array<Point, 4> points{at(0, 0), at(6, 60), at(12, 0), at(18, 600)};
    CHECK(spline_point(points, 0) == Point{6 * ONE, 40 * ONE});
    CHECK(spline_point(points, 0xFFFF).x > 11 * ONE);
    CHECK(spline_point(points, 0x8000).x == 9 * ONE);
}

TEST_CASE("an island outline is filled below its curve, a cavern's outside it", "[landgen]") {
    Generator island = generator(1920, 696);
    REQUIRE(build_outline(island, preset_outline(false, 0), false, 0x800));
    CHECK(island.art.pixel(960, 690) == 1);
    CHECK(island.art.pixel(960, 20) == 0);
    CHECK(island.art.pixel(5, 600) == 0);

    Generator cavern = generator(1920, 696);
    cavern.cavern = 1;
    REQUIRE(build_outline(cavern, preset_outline(true, 0), true, 0x800));
    CHECK(cavern.art.pixel(5, 5) == 1);
    CHECK(cavern.art.pixel(960, 300) == 0);

    // Past the capacity the outline is refused.
    Generator full = generator(1920, 696);
    CHECK_FALSE(build_outline(full, preset_outline(false, 1), false, 10));
}

TEST_CASE("the fill toggles a pixel per column on each edge, then fills columns by parity", "[landgen]") {
    // Fewer than five points: no span, nothing toggled; the columns keep
    // their parity from the cavern flag.
    Generator few = generator(16, 16);
    few.outline = {at(1, 1), at(5, 5), at(9, 9), at(12, 1)};
    fill_outline(few, false);
    CHECK(set_count(few) == 0);
    few.cavern = 1;
    fill_outline(few, false);
    CHECK(set_count(few) == 16 * 16);

    // Style 3 fills every 16th column only.
    Generator sparse = generator(64, 32);
    sparse.style = 3;
    sparse.cavern = 1;
    fill_outline(sparse, false);
    CHECK(sparse.art.pixel(0, 5) == 1);
    CHECK(sparse.art.pixel(16, 5) == 1);
    CHECK(sparse.art.pixel(1, 5) == 0);

    // A cavern closes its curve back to the start; edges at negative rows
    // toggle row 0.
    Generator closed = generator(64, 64);
    closed.outline = {at(10, -20), at(50, -20), at(50, 40), at(10, 40), at(10, -20), at(50, -20), at(50, 40)};
    fill_outline(closed, true);
    CHECK(set_count(closed) > 0);
}
