// SPDX-License-Identifier: GPL-3.0-or-later
// The game's lines on the back buffer, in 16.16 surface coordinates.
// Each plots through put_pixel, so pixels outside the clip rectangle are
// dropped one by one as the game drops them: on an IndexedSurface,
// or on any PixelTarget (another backend's recorder).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <expected>

namespace wh::renderer {

enum class LineFault {
    // A division whose quotient does not fit in 32 bits: WA.exe stops there.
    DIVIDE_FAULT,
    // A two-colour run whose end lies before its start, which WA.exe would
    // count down through 2^32 columns. Both are reached only by coordinates
    // near the ends of the 32-bit range, where the differences wrap.
    RUNAWAY_RUN,
};

// What a line or a dot plots on: a clip rectangle and a pixel writer that drops
// a pixel outside it.
class PixelTarget {
public:
    PixelTarget() = default;
    PixelTarget(const PixelTarget&) = default;
    PixelTarget(PixelTarget&&) = default;
    PixelTarget& operator=(const PixelTarget&) = default;
    PixelTarget& operator=(PixelTarget&&) = default;
    virtual ~PixelTarget() = default;

    [[nodiscard]] virtual const ClipRect& clip() const = 0;
    virtual void put_pixel(std::int32_t x, std::int32_t y, std::int32_t colour) = 0;
};

struct SurfacePoint {
    math::Fixed x{};
    math::Fixed y{};

    friend constexpr bool operator==(const SurfacePoint&, const SurfacePoint&) = default;
};

// Clips a segment to the clip rectangle: false when it lies wholly outside.
// Each end is moved along the segment onto the rectangle's edges: x first, then
// y, the first end before the second.
[[nodiscard]] std::expected<bool, LineFault> clip_segment(const ClipRect& clip, SurfacePoint& from, SurfacePoint& to);

// The one-colour line: one pixel per column (or per row, when the line is
// steeper than 45 degrees), both ends included, nothing at all when both ends
// fall in the same column (row).
[[nodiscard]] std::expected<void, LineFault> draw_line(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                       std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> draw_line(PixelTarget& target, SurfacePoint from, SurfacePoint to,
                                                       std::int32_t colour);

// The two-colour line: a ring of eight outline pixels along the line, then a
// 2x2 core in the core colour, per column (row), the last column (row) left
// out. A horizontal (vertical) line is moved up (left) a pixel.
[[nodiscard]] std::expected<void, LineFault> draw_two_colour_line(IndexedSurface& surface, SurfacePoint from,
                                                                  SurfacePoint to, std::int32_t core_colour,
                                                                  std::int32_t outline_colour);
[[nodiscard]] std::expected<void, LineFault> draw_two_colour_line(PixelTarget& target, SurfacePoint from,
                                                                  SurfacePoint to, std::int32_t core_colour,
                                                                  std::int32_t outline_colour);

// The lines' runs, also for the tests: the one-colour run along x or y, the
// two-colour outline along x or y, which order their ends themselves, and the
// core along x or y. The others take their ends ordered.
namespace line_runs {
[[nodiscard]] std::expected<void, LineFault> line_along_x(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                          std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> line_along_y(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                          std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> outline_along_x(IndexedSurface& surface, SurfacePoint from,
                                                             SurfacePoint to, std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> outline_along_y(IndexedSurface& surface, SurfacePoint from,
                                                             SurfacePoint to, std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> core_along_x(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                          std::int32_t colour);
[[nodiscard]] std::expected<void, LineFault> core_along_y(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                          std::int32_t colour);
}  // namespace line_runs

}  // namespace wh::renderer
