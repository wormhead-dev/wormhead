// SPDX-License-Identifier: GPL-3.0-or-later
// WA.exe's line rasterizers: the pixels of short shallow and steep lines,
// worked out by hand from what the original game plots, the clipping of a line
// to the rectangle, and the faults near the ends of the 32-bit range.
#include <wh/renderer/raster/lines.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <string>
#include <vector>

using wh::math::Fixed;
using wh::renderer::IndexedSurface;
using wh::renderer::LineFault;
using wh::renderer::SurfacePoint;
using wh::renderer::testing::picture;
namespace line_runs = wh::renderer::line_runs;

namespace {

constexpr std::int32_t MOST_NEGATIVE = std::numeric_limits<std::int32_t>::min();
constexpr std::int32_t MOST_POSITIVE = std::numeric_limits<std::int32_t>::max();

constexpr SurfacePoint at(std::int32_t x, std::int32_t y) { return {Fixed::from_int(x), Fixed::from_int(y)}; }

constexpr SurfacePoint raw(std::int32_t x, std::int32_t y) { return {Fixed::from_raw(x), Fixed::from_raw(y)}; }

std::vector<std::string> line(std::int32_t width, std::int32_t height, SurfacePoint from, SurfacePoint to) {
    IndexedSurface surface(width, height);
    REQUIRE(wh::renderer::draw_line(surface, from, to, 1).has_value());
    return picture(surface);
}

std::vector<std::string> two_colour_line(std::int32_t width, std::int32_t height, SurfacePoint from, SurfacePoint to) {
    IndexedSurface surface(width, height);
    REQUIRE(wh::renderer::draw_two_colour_line(surface, from, to, 5, 6).has_value());
    return picture(surface);
}

}  // namespace

TEST_CASE("a shallow line has a pixel in every column, both ends included", "[lines]") {
    const std::vector<std::string> expected{"........", ".1......", "..11....", "....11..", "........"};
    CHECK(line(8, 5, at(1, 1), at(5, 3)) == expected);
    CHECK(line(8, 5, at(5, 3), at(1, 1)) == expected);
}

TEST_CASE("a steep line has a pixel in every row", "[lines]") {
    const std::vector<std::string> expected{"..1...", "..1...", "...1..", "...1..", "...1.."};
    CHECK(line(6, 5, at(2, 0), at(3, 4)) == expected);
    CHECK(line(6, 5, at(3, 4), at(2, 0)) == expected);
}

TEST_CASE("a line within one column draws nothing", "[lines]") {
    CHECK(line(4, 3, raw(0x13333, 0x10000), raw(0x1B333, 0x10000)) == std::vector<std::string>{"....", "....", "...."});
    CHECK(line(4, 3, raw(0x10000, 0x3333), raw(0x10000, 0x8000)) == std::vector<std::string>{"....", "....", "...."});
}

TEST_CASE("a line is clipped to the clip rectangle", "[lines]") {
    CHECK(line(6, 3, at(-2, 1), at(4, 1)) == std::vector<std::string>{"......", "11111.", "......"});
    CHECK(line(6, 3, at(2, 1), at(9, 1)) == std::vector<std::string>{"......", "..1111", "......"});
    CHECK(line(4, 6, at(1, -3), at(1, 2)) == std::vector<std::string>{".1..", ".1..", ".1..", "....", "....", "...."});
    CHECK(line(4, 6, at(2, 3), at(2, 9)) == std::vector<std::string>{"....", "....", "....", "..1.", "..1.", "..1."});
}

TEST_CASE("a line wholly outside draws nothing", "[lines]") {
    const std::vector<std::string> empty{"....", "....", "...."};
    CHECK(line(4, 3, at(-5, 1), at(-1, 2)) == empty);
    // Outside on different sides of the corner: rejected once x is clipped.
    CHECK(line(4, 3, at(-10, 1), at(20, -30)) == empty);
    CHECK(line(4, 3, at(-10, 1), at(20, 32)) == empty);
}

TEST_CASE("clipping moves each end onto the rectangle along the segment", "[lines]") {
    const wh::renderer::ClipRect clip{0, 0, 8, 8};
    SurfacePoint from = at(-4, 2);
    SurfacePoint to = at(4, 6);
    REQUIRE(wh::renderer::clip_segment(clip, from, to) == true);
    CHECK(from == at(0, 4));
    CHECK(to == at(4, 6));
    from = at(4, -2);
    to = at(6, 10);
    REQUIRE(wh::renderer::clip_segment(clip, from, to) == true);
    CHECK(from == SurfacePoint{Fixed::from_raw(0x45554), Fixed::from_int(0)});
    CHECK(to == SurfacePoint{Fixed::from_raw(0x5AAAA), Fixed::from_int(8)});
    from = at(10, 3);
    to = at(2, 3);
    REQUIRE(wh::renderer::clip_segment(clip, from, to) == true);
    CHECK(from == at(8, 3));
}

TEST_CASE("an end clipped through a wrapped difference can leave both ends outside", "[lines]") {
    // Found by a search over a model of the line's clipping: y's difference
    // wraps, so moving y onto the rectangle carries x out past its edge again.
    const wh::renderer::ClipRect clip{0, 0, 8, 8};
    SurfacePoint from = raw(-416313, 473877332);
    SurfacePoint to = raw(308994, -1760433321);
    CHECK(wh::renderer::clip_segment(clip, from, to) == false);
    from = raw(139272, -2034219002);
    to = raw(-1154150, 474309037);
    CHECK(wh::renderer::clip_segment(clip, from, to) == false);
    // Kept, with one end still outside in x.
    from = raw(-1123082, 1934618497);
    to = raw(1421163, -2030897601);
    CHECK(wh::renderer::clip_segment(clip, from, to) == true);
    CHECK(from == raw(-16058480, 524288));
    CHECK(to == raw(17104019, 0));
    from = raw(536300, 791051);
    to = raw(430974, -2147385948);
    CHECK(wh::renderer::clip_segment(clip, from, to) == true);
    CHECK(from == raw(536312, 524288));
    CHECK(to == raw(325619, 0));
    from = raw(0x10000, MOST_NEGATIVE);
    to = raw(0x10000, MOST_POSITIVE);
    CHECK(wh::renderer::clip_segment(clip, from, to) == std::unexpected(LineFault::DIVIDE_FAULT));
}

TEST_CASE("a division that overflows is WA.exe's fault", "[lines]") {
    IndexedSurface surface(4, 4);
    // INT_MAX - INT_MIN wraps to -1: the clip's ratio overflows.
    CHECK(wh::renderer::draw_line(surface, raw(MOST_NEGATIVE, 0), raw(MOST_POSITIVE, 0), 1) ==
          std::unexpected(LineFault::DIVIDE_FAULT));
    CHECK(wh::renderer::draw_two_colour_line(surface, raw(MOST_NEGATIVE, 0x10000), raw(MOST_POSITIVE, 0x10000), 1, 2) ==
          std::unexpected(LineFault::DIVIDE_FAULT));
}

TEST_CASE("a two-colour step is an outline ring under a 2x2 core", "[lines]") {
    // A horizontal line is moved up a pixel; one column, the last left out.
    CHECK(two_colour_line(5, 5, at(1, 2), at(2, 2)) ==
          std::vector<std::string>{".66..", "6556.", "6556.", ".66..", "....."});
}

TEST_CASE("a two-colour line runs along its longer axis", "[lines]") {
    CHECK(two_colour_line(6, 5, at(1, 2), at(3, 3)) ==
          std::vector<std::string>{"......", ".666..", "65556.", "65556.", ".666.."});
    // A vertical line is moved left a pixel.
    CHECK(two_colour_line(5, 6, at(2, 1), at(2, 3)) ==
          std::vector<std::string>{".66..", "6556.", "6556.", "6556.", ".66..", "....."});
    CHECK(two_colour_line(5, 6, at(2, 3), at(2, 1)) == two_colour_line(5, 6, at(2, 1), at(2, 3)));
    // A steep line is not moved: its column starts a quarter in.
    CHECK(two_colour_line(5, 6, at(1, 1), at(2, 3)) == two_colour_line(5, 6, at(2, 1), at(2, 3)));
}

TEST_CASE("a two-colour line wholly outside draws nothing", "[lines]") {
    CHECK(two_colour_line(4, 3, at(-6, 1), at(-2, 1)) == std::vector<std::string>{"....", "....", "...."});
}

TEST_CASE("the outline runs order their ends; a core run backwards is a runaway", "[lines]") {
    IndexedSurface forward(6, 6);
    IndexedSurface backward(6, 6);
    REQUIRE(line_runs::outline_along_x(forward, at(1, 2), at(3, 2), 6).has_value());
    REQUIRE(line_runs::outline_along_x(backward, at(3, 2), at(1, 2), 6).has_value());
    CHECK(picture(forward) == picture(backward));
    REQUIRE(line_runs::outline_along_y(forward, at(2, 1), at(2, 4), 7).has_value());
    REQUIRE(line_runs::outline_along_y(backward, at(2, 4), at(2, 1), 7).has_value());
    CHECK(picture(forward) == picture(backward));
    CHECK(line_runs::core_along_x(forward, at(5, 0), at(1, 0), 1) == std::unexpected(LineFault::RUNAWAY_RUN));
    CHECK(line_runs::core_along_y(forward, at(0, 5), at(0, 1), 1) == std::unexpected(LineFault::RUNAWAY_RUN));
    CHECK(line_runs::outline_along_x(forward, raw(0x18000, 0), raw(0x1C000, 0), 1).has_value());
}

TEST_CASE("a steep line is its run along y", "[lines]") {
    IndexedSurface run(6, 6);
    IndexedSurface drawn(6, 6);
    REQUIRE(line_runs::line_along_y(run, at(1, 0), at(2, 5), 3).has_value());
    REQUIRE(wh::renderer::draw_line(drawn, at(1, 0), at(2, 5), 3).has_value());
    CHECK(picture(run) == picture(drawn));
}

TEST_CASE("a run whose slope overflows is WA.exe's fault", "[lines]") {
    IndexedSurface surface(4, 4);
    // One raw unit across a column edge with a pixel of rise: 2^32 per column.
    CHECK(line_runs::line_along_x(surface, raw(0xFFFF, 0), raw(0x10000, 0x10000), 1) ==
          std::unexpected(LineFault::DIVIDE_FAULT));
    CHECK(line_runs::core_along_y(surface, raw(0, 0xFFFF), raw(0x10000, 0x10000), 1) ==
          std::unexpected(LineFault::DIVIDE_FAULT));
}
