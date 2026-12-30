// SPDX-License-Identifier: GPL-3.0-or-later
// Draws boxes, polygons and discs on the land, and asks what is there.
#include <drawing/canvas.hh>

#include <drawing/floor_divide.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// A polygon's edges are followed in 1/65536 of a pixel.
constexpr std::int64_t FRACTION = 0x10000;

Box sorted_box(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) {
    return {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
}

bool on_map(const Box& box) {
    return box.left >= 0 && box.top >= 0 && box.right <= MAP_WIDTH && box.bottom <= MAP_HEIGHT;
}

bool overlap(const Box& a, const Box& b) {
    return a.left < b.right && a.right > b.left && a.top < b.bottom && a.bottom > b.top;
}

std::uint8_t cell_of(Paint paint) { return static_cast<std::uint8_t>(paint == Paint::LAND ? 1 : 0); }

// Whether every pixel of a box on the map has the paint.
bool all_painted(const Mask& land, const Box& box, Paint paint) {
    for (std::int32_t y = box.top; y < box.bottom; ++y) {
        const auto row = land.span(y, box.left, box.right);

        if (!std::ranges::all_of(row, [&](std::uint8_t cell) { return cell == cell_of(paint); })) {
            return false;
        }
    }

    return true;
}

// Where a row's upper or lower side crosses the edges, from left to right.
std::vector<std::int64_t> crossings(const std::vector<Point>& points, std::int32_t y, bool upper) {
    std::vector<std::int64_t> found;

    for (std::size_t at = 0; at < points.size(); ++at) {
        Point from = points[at];
        Point to = points[(at + 1) % points.size()];

        if (from.y > to.y) {
            std::swap(from, to);
        }

        const bool crossed = upper ? from.y < y && y <= to.y : from.y <= y && y < to.y;

        if (crossed) {
            const std::int64_t across = std::int64_t{to.x - from.x} * (y - from.y) * FRACTION;
            found.push_back(from.x * FRACTION + floor_divide(across, to.y - from.y));
        }
    }

    std::ranges::sort(found);
    return found;
}

}  // namespace

Canvas::Canvas() : land_(MAP_WIDTH, MAP_HEIGHT) {}

Canvas::Canvas(Mask land) : land_(std::move(land)) {}

void Canvas::rect(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1, Paint paint) {
    const Box box = sorted_box(x0, y0, x1, y1);
    const std::int32_t left = std::clamp(box.left, 0, MAP_WIDTH);
    const std::int32_t right = std::clamp(box.right, 0, MAP_WIDTH);

    for (std::int32_t y = std::max(box.top, 0); y < std::min(box.bottom, MAP_HEIGHT); ++y) {
        std::ranges::fill(land_.span(y, left, right), cell_of(paint));
    }
}

void Canvas::polygon(const std::vector<Point>& points, Paint paint) {
    const auto [highest, lowest] = std::ranges::minmax(points, {}, &Point::y);

    for (std::int32_t y = std::max(highest.y, 0); y <= std::min(lowest.y, MAP_HEIGHT - 1); ++y) {
        // The pixels between two crossings on either side of the row.
        for (const bool upper : {true, false}) {
            const std::vector<std::int64_t> found = crossings(points, y, upper);

            for (std::size_t at = 0; at < found.size(); at += 2) {
                const std::int64_t first = -floor_divide(-found[at], FRACTION);
                const std::int64_t last = floor_divide(found[at + 1], FRACTION);
                rect(static_cast<std::int32_t>(first), y, static_cast<std::int32_t>(std::max(first, last + 1)), y + 1,
                     paint);
            }
        }
    }
}

void Canvas::disc(std::int32_t x, std::int32_t y, std::int32_t radius) {
    for (std::int32_t down = -radius; down <= radius; ++down) {
        std::int32_t across = radius;

        while (across * across + down * down > radius * radius) {
            --across;
        }

        rect(x - across, y + down, x + across + 1, y + down + 1);
    }
}

bool Canvas::is_free(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) const {
    const Box box = sorted_box(x0, y0, x1, y1);

    if (open_air_ && overlap(box, *open_air_)) {
        return false;
    }

    return on_map(box) && all_painted(land_, box, Paint::AIR);
}

bool Canvas::is_filled(std::int32_t x0, std::int32_t y0, std::int32_t x1, std::int32_t y1) const {
    const Box box = sorted_box(x0, y0, x1, y1);
    return on_map(box) && all_painted(land_, box, Paint::LAND);
}

std::optional<std::int32_t> Canvas::land_below(std::int32_t left, std::int32_t right, std::int32_t top) const {
    for (std::int32_t y = top; y < MAP_HEIGHT; ++y) {
        if (!all_painted(land_, {left, y, right, y + 1}, Paint::AIR)) {
            return y;
        }
    }

    return std::nullopt;
}

}  // namespace wh::shopper_map_generator
