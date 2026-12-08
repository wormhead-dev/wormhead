// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/raster/lines.hh>

#include <raster/stamps.hh>

#include <wh/math/wrapping.hh>

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <utility>

namespace wh::renderer {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

constexpr std::uint32_t WHOLE_PIXELS_MASK = 0xFFFF0000;
constexpr std::int32_t HALF_PIXEL = 0x8000;
constexpr std::int32_t ONE_PIXEL = 0x10000;

// The centre of the pixel a 16.16 coordinate falls in.
std::int32_t pixel_centre(std::int32_t value) {
    return wrapping_add(static_cast<std::int32_t>(static_cast<std::uint32_t>(value) & WHOLE_PIXELS_MASK), HALF_PIXEL);
}

// A 16.16 product: bits 16..47 of the signed product.
std::int32_t multiply(std::int32_t a, std::int32_t b) {
    return (math::Fixed::from_raw(a) * math::Fixed::from_raw(b)).raw();
}

std::expected<std::int32_t, LineFault> divide(std::int32_t numerator, std::int32_t denominator) {
    const std::optional<std::int32_t> quotient = math::fixed_divide(numerator, denominator);
    if (!quotient) {
        return std::unexpected(LineFault::DIVIDE_FAULT);
    }

    return *quotient;
}

// A run along one axis (the major one), with the other (minor) following
// the slope. Ends in 16.16, ordered by the callers.
struct RunEnds {
    std::int32_t major0;
    std::int32_t minor0;
    std::int32_t major1;
    std::int32_t minor1;
};

RunEnds along_x(SurfacePoint from, SurfacePoint to) { return {from.x.raw(), from.y.raw(), to.x.raw(), to.y.raw()}; }

RunEnds along_y(SurfacePoint from, SurfacePoint to) { return {from.y.raw(), from.x.raw(), to.y.raw(), to.x.raw()}; }

// Where a run starts and how it steps: the first column (row) in whole
// pixels, the minor coordinate there in 16.16, its step per column and the
// number of columns.
struct Run {
    std::int32_t major;
    std::int32_t minor;
    std::int32_t slope;
    std::int32_t columns;
};

enum class RunKind {
    // From the first end's own minor coordinate, both ends' columns included.
    ONE_COLOUR,
    // The minor coordinate first moved to the first column's centre, the last
    // column left out.
    TWO_COLOUR,
};

// The run between two ends; nothing when both lie in the same column.
std::expected<std::optional<Run>, LineFault> plan_run(const RunEnds& ends, RunKind kind) {
    const std::int32_t start = pixel_centre(ends.major0);
    const std::int32_t end = pixel_centre(ends.major1);
    if (start == end) {
        return std::nullopt;
    }

    const auto slope = divide(wrapping_sub(ends.minor1, ends.minor0), wrapping_sub(ends.major1, ends.major0));
    if (!slope) {
        return std::unexpected(slope.error());
    }

    const std::int32_t steps = wrapping_sub(end, start) >> 16;

    if (kind == RunKind::ONE_COLOUR) {
        return Run{.major = start >> 16, .minor = ends.minor0, .slope = *slope, .columns = steps + 1};
    }

    if (steps < 0) {
        return std::unexpected(LineFault::RUNAWAY_RUN);
    }

    return Run{.major = start >> 16,
               .minor = wrapping_add(ends.minor0, multiply(*slope, wrapping_sub(start, ends.major0))),
               .slope = *slope,
               .columns = steps};
}

enum class Axis {
    X,
    Y,
};

// One pixel per column, the minor coordinate rounded to the nearest pixel.
template <typename Target>
std::expected<void, LineFault> plot_run(Target& surface, const RunEnds& ends, Axis axis, std::int32_t colour) {
    const auto planned = plan_run(ends, RunKind::ONE_COLOUR);
    if (!planned) {
        return std::unexpected(planned.error());
    }

    if (!*planned) {
        return {};
    }

    Run run = **planned;
    for (std::int32_t column = 0; column < run.columns; ++column) {
        const std::int32_t minor = wrapping_add(run.minor, HALF_PIXEL) >> 16;

        if (axis == Axis::X) {
            surface.put_pixel(run.major, minor, colour);
        } else {
            surface.put_pixel(minor, run.major, colour);
        }

        run.minor = wrapping_add(run.minor, run.slope);
        ++run.major;
    }

    return {};
}

// A stamp per column at the minor coordinate's whole pixel.
template <typename Target>
std::expected<void, LineFault> stamp_run(Target& surface, const RunEnds& ends, Axis axis,
                                         std::span<const PixelOffset> stamp, std::int32_t colour) {
    const auto planned = plan_run(ends, RunKind::TWO_COLOUR);
    if (!planned) {
        return std::unexpected(planned.error());
    }

    if (!*planned) {
        return {};
    }

    Run run = **planned;
    for (std::int32_t column = 0; column < run.columns; ++column) {
        const std::int32_t minor = run.minor >> 16;
        const std::int32_t x = axis == Axis::X ? run.major : minor;
        const std::int32_t y = axis == Axis::X ? minor : run.major;

        for (const PixelOffset& offset : stamp) {
            surface.put_pixel(x + offset.x, y + offset.y, colour);
        }

        run.minor = wrapping_add(run.minor, run.slope);
        ++run.major;
    }

    return {};
}

std::int32_t magnitude(std::int32_t value) { return math::wrapping_abs(value); }

}  // namespace

std::expected<bool, LineFault> clip_segment(const ClipRect& clip, SurfacePoint& from, SurfacePoint& to) {
    const auto edge = [](std::int32_t pixels) {
        return static_cast<std::int32_t>(static_cast<std::uint32_t>(pixels) << 16U);
    };
    const std::int32_t left = edge(clip.left);
    const std::int32_t top = edge(clip.top);
    const std::int32_t right = edge(clip.right);
    const std::int32_t bottom = edge(clip.bottom);
    std::int32_t x0 = from.x.raw();
    std::int32_t y0 = from.y.raw();
    std::int32_t x1 = to.x.raw();
    std::int32_t y1 = to.y.raw();

    const auto outcode = [&](std::int32_t x, std::int32_t y) {
        return (x < left ? 1 : 0) | (x > right ? 2 : 0) | (y < top ? 4 : 0) | (y > bottom ? 8 : 0);
    };

    if ((outcode(x0, y0) & outcode(x1, y1)) != 0) {
        return false;
    }

    // Moves an end lying past `low` or `high` onto that edge along the
    // segment to the other end, carrying its other coordinate with it.
    struct EndOnAxis {
        std::int32_t& moved;
        std::int32_t& follower;
        const std::int32_t& other;
        const std::int32_t& other_follower;
    };

    const auto clamp_ends = [](std::array<EndOnAxis, 2> ends, std::int32_t low,
                               std::int32_t high) -> std::expected<void, LineFault> {
        for (EndOnAxis& end : ends) {
            if (end.moved >= low && end.moved <= high) {
                continue;
            }

            const std::int32_t edge_value = end.moved < low ? low : high;
            const auto ratio = divide(wrapping_sub(edge_value, end.moved), wrapping_sub(end.other, end.moved));
            if (!ratio) {
                return std::unexpected(ratio.error());
            }

            end.follower = wrapping_add(end.follower, multiply(wrapping_sub(end.other_follower, end.follower), *ratio));
            end.moved = edge_value;
        }

        return {};
    };

    if (auto clamped = clamp_ends({{{x0, y0, x1, y1}, {x1, y1, x0, y0}}}, left, right); !clamped) {
        return std::unexpected(clamped.error());
    }

    if ((y0 < top && y1 < top) || (y0 > bottom && y1 > bottom)) {
        return false;
    }

    if (auto clamped = clamp_ends({{{y0, x0, y1, x1}, {y1, x1, y0, x0}}}, top, bottom); !clamped) {
        return std::unexpected(clamped.error());
    }

    if ((x0 < left && x1 < left) || (x0 > right && x1 > right)) {
        return false;
    }

    from = {math::Fixed::from_raw(x0), math::Fixed::from_raw(y0)};
    to = {math::Fixed::from_raw(x1), math::Fixed::from_raw(y1)};
    return true;
}

namespace {

// The runs and the lines on any target with clip() and put_pixel(): an
// IndexedSurface, or a PixelTarget.
template <typename Target>
std::expected<void, LineFault> line_along_x_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return plot_run(surface, along_x(from, to), Axis::X, colour);
}

template <typename Target>
std::expected<void, LineFault> line_along_y_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return plot_run(surface, along_y(from, to), Axis::Y, colour);
}

template <typename Target>
std::expected<void, LineFault> outline_along_x_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                                  std::int32_t colour) {
    if (from.x > to.x) {
        std::swap(from, to);
    }

    return stamp_run(surface, along_x(from, to), Axis::X, DOT_OUTLINE, colour);
}

template <typename Target>
std::expected<void, LineFault> outline_along_y_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                                  std::int32_t colour) {
    if (from.y > to.y) {
        std::swap(from, to);
    }

    return stamp_run(surface, along_y(from, to), Axis::Y, DOT_OUTLINE, colour);
}

template <typename Target>
std::expected<void, LineFault> core_along_x_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return stamp_run(surface, along_x(from, to), Axis::X, DOT_CORE, colour);
}

template <typename Target>
std::expected<void, LineFault> core_along_y_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return stamp_run(surface, along_y(from, to), Axis::Y, DOT_CORE, colour);
}

template <typename Target>
std::expected<void, LineFault> draw_line_on(Target& surface, SurfacePoint from, SurfacePoint to, std::int32_t colour) {
    const bool steep =
        magnitude(wrapping_sub(to.x.raw(), from.x.raw())) < magnitude(wrapping_sub(to.y.raw(), from.y.raw()));
    if (steep ? from.y > to.y : from.x > to.x) {
        std::swap(from, to);
    }

    const auto clipped = clip_segment(surface.clip(), from, to);
    if (!clipped) {
        return std::unexpected(clipped.error());
    }

    if (!*clipped) {
        return {};
    }

    return steep ? line_along_y_on(surface, from, to, colour) : line_along_x_on(surface, from, to, colour);
}

template <typename Target>
std::expected<void, LineFault> draw_two_colour_line_on(Target& surface, SurfacePoint from, SurfacePoint to,
                                                       std::int32_t core_colour, std::int32_t outline_colour) {
    const std::int32_t width = magnitude(wrapping_sub(to.x.raw(), from.x.raw()));
    const std::int32_t height = magnitude(wrapping_sub(to.y.raw(), from.y.raw()));
    const bool steep = width < height;
    // A line along an axis is moved off it by a pixel.
    const math::Fixed shift = math::Fixed::from_raw(ONE_PIXEL);

    if (steep && width == 0) {
        from.x -= shift;
        to.x -= shift;
    } else if (!steep && height == 0) {
        from.y -= shift;
        to.y -= shift;
    }

    if (steep ? from.y > to.y : from.x > to.x) {
        std::swap(from, to);
    }

    const auto clipped = clip_segment(surface.clip(), from, to);
    if (!clipped) {
        return std::unexpected(clipped.error());
    }

    if (!*clipped) {
        return {};
    }

    // The outline first; a fault in it stops the line, as it stops WA.exe.
    if (steep) {
        return outline_along_y_on(surface, from, to, outline_colour).and_then([&] {
            return core_along_y_on(surface, from, to, core_colour);
        });
    }

    return outline_along_x_on(surface, from, to, outline_colour).and_then([&] {
        return core_along_x_on(surface, from, to, core_colour);
    });
}

}  // namespace

std::expected<void, LineFault> draw_line(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                         std::int32_t colour) {
    return draw_line_on(surface, from, to, colour);
}

std::expected<void, LineFault> draw_line(PixelTarget& target, SurfacePoint from, SurfacePoint to, std::int32_t colour) {
    return draw_line_on(target, from, to, colour);
}

std::expected<void, LineFault> draw_two_colour_line(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                                    std::int32_t core_colour, std::int32_t outline_colour) {
    return draw_two_colour_line_on(surface, from, to, core_colour, outline_colour);
}

std::expected<void, LineFault> draw_two_colour_line(PixelTarget& target, SurfacePoint from, SurfacePoint to,
                                                    std::int32_t core_colour, std::int32_t outline_colour) {
    return draw_two_colour_line_on(target, from, to, core_colour, outline_colour);
}

namespace line_runs {

std::expected<void, LineFault> line_along_x(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                            std::int32_t colour) {
    return line_along_x_on(surface, from, to, colour);
}

std::expected<void, LineFault> line_along_y(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                            std::int32_t colour) {
    return line_along_y_on(surface, from, to, colour);
}

std::expected<void, LineFault> outline_along_x(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return outline_along_x_on(surface, from, to, colour);
}

std::expected<void, LineFault> outline_along_y(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                               std::int32_t colour) {
    return outline_along_y_on(surface, from, to, colour);
}

std::expected<void, LineFault> core_along_x(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                            std::int32_t colour) {
    return core_along_x_on(surface, from, to, colour);
}

std::expected<void, LineFault> core_along_y(IndexedSurface& surface, SurfacePoint from, SurfacePoint to,
                                            std::int32_t colour) {
    return core_along_y_on(surface, from, to, colour);
}

}  // namespace line_runs

}  // namespace wh::renderer
