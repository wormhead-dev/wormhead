// SPDX-License-Identifier: GPL-3.0-or-later
// The random terrain's shape: the outline the generator draws for styles
// 0, 2 and 3, its subdivision and the B-spline fill. Private to wh-assets.
#pragma once

#include <landgen/generator.hh>

#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::assets::landgen {

// The line from (x0, y0) to (x1, y1) (16.16), stepped along its longer axis
// between pixel centres. Drawing stores `colour` into the art at each step
// and gives 0; testing gives the sum of the art pixels it passes, both
// where the step lands and, when the shorter axis moves to another pixel,
// where it moves to.
std::int32_t trace_line(Generator& generator, Point from, Point to, bool draw, std::uint8_t colour);

// The segment from `from` to `to` cut in two until each piece is shorter
// than `min_length` pixels, each cut's midpoint pushed sideways by the
// random state (and kept in the middle where that would leave the margin of
// 16 pixels or cross land already drawn); the pieces' starts go onto the
// outline. The art keeps the pieces as drawn lines.
void subdivide(Generator& generator, Point from, Point to, std::int32_t min_length, std::uint32_t random);

// The preset outlines the generator picks by variant, 16.16; the cavern's
// are closed.
[[nodiscard]] std::span<const Point> preset_outline(bool cavern, std::int32_t variant);

// The outline through the preset points, subdivided, the art cleared and
// the shape filled. False, with the art as the subdivision left it, when
// the outline outgrows `capacity` points (the game takes
// random_terrain_outline_capacity and may crash past that).
[[nodiscard]] bool build_outline(Generator& generator, std::span<const Point> controls, bool cavern,
                                 std::size_t capacity);

// The uniform cubic B-spline through four points at t (16.16).
[[nodiscard]] Point spline_point(std::span<const Point, 4> points, std::int32_t t);

// The closed B-spline of the outline, five steps a span, each edge toggling
// one art pixel per column it crosses, then every column (every 16th for
// style 3) filled downward by parity from the cavern flag.
void fill_outline(Generator& generator, bool cavern);

}  // namespace wh::assets::landgen
