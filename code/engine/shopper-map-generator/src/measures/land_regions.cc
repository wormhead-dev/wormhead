// SPDX-License-Identifier: GPL-3.0-or-later
// Closes narrow gaps, finds the places a box fits and numbers the pieces a
// mask falls into.
#include <measures/land_regions.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// Half of a worm's width: a gap narrower than twice this and one is closed.
constexpr std::int32_t REACH = 4;
// Air round the map while gaps are closed, so that its edges are no land.
constexpr std::int32_t PADDING = 2 * REACH;
// The largest pocket filled, in places a worm could stand at.
constexpr std::uint32_t LARGEST_POCKET = 1200;

enum class Axis : std::uint8_t {
    ACROSS,
    DOWN,
};

// Sets every cell within reach of a cell that has the value, along one axis.
Mask spread(const Mask& from, Axis axis, bool value) {
    const bool across = axis == Axis::ACROSS;
    const std::int32_t lines = across ? from.height() : from.width();
    const std::int32_t length = across ? from.width() : from.height();
    Mask to = from;

    for (std::int32_t line = 0; line < lines; ++line) {
        const auto has_value = [&](std::int32_t at) {
            return (across ? from.at(at, line) : from.at(line, at)) == value;
        };
        const auto give_value = [&](std::int32_t at) {
            if (across) {
                to.set(at, line, value);
            } else {
                to.set(line, at, value);
            }
        };
        std::int32_t since = PADDING;

        for (std::int32_t at = 0; at < length; ++at) {
            since = has_value(at) ? 0 : since + 1;

            if (since <= REACH) {
                give_value(at);
            }
        }

        since = PADDING;

        for (std::int32_t at = length - 1; at >= 0; --at) {
            since = has_value(at) ? 0 : since + 1;

            if (since <= REACH) {
                give_value(at);
            }
        }
    }

    return to;
}

void copy_part(const Mask& from, std::int32_t from_at, Mask& to, std::int32_t to_at, BoxSize part) {
    for (std::int32_t y = 0; y < part.height; ++y) {
        const auto row = from.span(from_at + y, from_at, from_at + part.width);
        std::ranges::copy(row, to.span(to_at + y, to_at, to_at + part.width).begin());
    }
}

}  // namespace

Mask close_narrow_gaps(const Mask& land) {
    const BoxSize size{.width = land.width(), .height = land.height()};
    Mask padded(size.width + 2 * PADDING, size.height + 2 * PADDING);
    copy_part(land, 0, padded, PADDING, size);
    // Grown by the reach and shrunk again: only what grew together stays.
    const Mask grown = spread(spread(padded, Axis::DOWN, true), Axis::ACROSS, true);
    const Mask shrunk = spread(spread(grown, Axis::DOWN, false), Axis::ACROSS, false);
    Mask closed(size.width, size.height);
    copy_part(shrunk, PADDING, closed, 0, size);
    return closed;
}

Mask places_for(const Mask& land, BoxSize box) {
    // How much land lies above and to the left of each corner.
    const std::size_t stride = static_cast<std::size_t>(land.width()) + 1;
    std::vector<std::int32_t> total(stride * (static_cast<std::size_t>(land.height()) + 1));

    for (std::int32_t y = 0; y < land.height(); ++y) {
        const auto row = land.span(y, 0, land.width());
        const std::size_t above = static_cast<std::size_t>(y) * stride;
        std::int32_t in_row = 0;

        for (std::size_t x = 0; x < row.size(); ++x) {
            in_row += row[x];
            total[above + stride + x + 1] = total[above + x + 1] + in_row;
        }
    }

    Mask places(land.width() - box.width + 1, land.height() - box.height + 1);
    const auto wide = static_cast<std::size_t>(box.width);
    const std::size_t down = static_cast<std::size_t>(box.height) * stride;

    for (std::int32_t y = 0; y < places.height(); ++y) {
        const std::size_t top = static_cast<std::size_t>(y) * stride;
        const auto row = places.span(y, 0, places.width());

        for (std::size_t x = 0; x < row.size(); ++x) {
            const std::int32_t inside =
                total[top + down + x + wide] - total[top + x + wide] - total[top + down + x] + total[top + x];
            row[x] = static_cast<std::uint8_t>(inside == 0 ? 1 : 0);
        }
    }

    return places;
}

Regions::Regions(const Mask& mask, Neighbours neighbours) : width_(mask.width()), labels_(mask.cells().size()) {
    struct Cell {
        std::int32_t x = 0;
        std::int32_t y = 0;
    };

    // The four sides first, then the corners.
    static constexpr std::array<Cell, 8> AROUND{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {-1, 1}, {1, -1}, {-1, -1}}};
    const std::span<const Cell> around = std::span(AROUND).first(neighbours == Neighbours::SIDES ? 4 : 8);
    std::vector<Cell> open;
    const auto visit = [&](Cell cell) {
        std::uint32_t& label = labels_[static_cast<std::size_t>(cell.y) * static_cast<std::size_t>(width_) +
                                       static_cast<std::size_t>(cell.x)];

        if (label == 0 && mask.at(cell.x, cell.y)) {
            label = count_;
            open.push_back(cell);
        }
    };

    for (std::int32_t y = 0; y < mask.height(); ++y) {
        for (std::int32_t x = 0; x < mask.width(); ++x) {
            if (at(x, y) != 0 || !mask.at(x, y)) {
                continue;
            }

            ++count_;
            visit({x, y});

            while (!open.empty()) {
                const Cell cell = open.back();
                open.pop_back();

                for (const Cell step : around) {
                    const Cell next{cell.x + step.x, cell.y + step.y};

                    if (next.x >= 0 && next.y >= 0 && next.x < mask.width() && next.y < mask.height()) {
                        visit(next);
                    }
                }
            }
        }
    }
}

Mask fill_pockets(const Mask& land) {
    const Mask places = places_for(close_narrow_gaps(land), WORM_BOX);
    const Regions regions(places, Neighbours::SIDES);
    std::vector<std::uint32_t> sizes(std::size_t{regions.count()} + 1);

    for (std::int32_t y = 0; y < places.height(); ++y) {
        for (std::int32_t x = 0; x < places.width(); ++x) {
            ++sizes[regions.at(x, y)];
        }
    }

    sizes[0] = 0;
    const std::uint32_t largest = std::ranges::max(sizes);
    Mask filled = land;

    for (std::int32_t y = 0; y < places.height(); ++y) {
        for (std::int32_t x = 0; x < places.width(); ++x) {
            const std::uint32_t region = regions.at(x, y);

            if (region == 0 || sizes[region] > LARGEST_POCKET || sizes[region] == largest) {
                continue;
            }

            for (std::int32_t row = y; row < y + WORM_BOX.height; ++row) {
                std::ranges::fill(filled.span(row, x, x + WORM_BOX.width), std::uint8_t{1});
            }
        }
    }

    return filled;
}

}  // namespace wh::shopper_map_generator
