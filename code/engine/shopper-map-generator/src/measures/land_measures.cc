// SPDX-License-Identifier: GPL-3.0-or-later
// Takes every measure of a land in whole numbers.
#include <measures/land_measures.hh>

#include <drawing/canvas.hh>
#include <measures/crate_landings.hh>
#include <measures/land_regions.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <numeric>
#include <span>
#include <utility>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

constexpr std::int32_t MIDDLE = MAP_WIDTH / 2;

// How far from the top or bottom, and from a side, land counts as the frame.
constexpr std::int32_t FRAME_BAND = 83;
constexpr std::int32_t FRAME_SIDE = 96;
// The shortest edge that counts as straight.
constexpr std::int32_t STRAIGHT = 24;
// A ledge counts when it gets one crate in this many.
constexpr std::int64_t CRATES_PER_LEDGE = 200;
constexpr std::size_t BUSIEST = 3;
constexpr std::int32_t FIFTHS = 5;
constexpr std::int32_t THIRDS = 3;

// The rope is thrown in five directions, up to its default length.
constexpr std::int32_t ROPE_LENGTH = 420;
constexpr std::int32_t ROPE_CELL = 4;  // looked at in cells of this size
constexpr std::int32_t ROPE_CELL_LAND = 8;  // a cell is land from this many pixels
constexpr std::size_t ROPE_STRIDE = 3;  // every third open cell is tried
constexpr std::int32_t ROPE_BITS = 24;
constexpr std::int64_t ROPE_ONE = std::int64_t{1} << ROPE_BITS;

struct Direction {
    std::int64_t across = 0;  // in 1/ROPE_ONE
    std::int64_t up = 0;
};

// Sines and cosines of -45, -22, 0, 22 and 45 degrees.
constexpr std::array<Direction, 5> ROPE_DIRECTIONS{{
    {-11863283, 11863283},
    {-6284856, 15555564},
    {0, ROPE_ONE},
    {6284856, 15555564},
    {11863283, 11863283},
}};

// A worm hides where it stands with a roof this near above its feet and a
// wall this near beside it.
constexpr std::int32_t ROOF_FROM = 16;
constexpr std::int32_t ROOF_TO = 80;
constexpr std::int32_t WALL_FROM = 5;
constexpr std::int32_t WALL_TO = 60;
constexpr std::int32_t WALL_ABOVE_FEET = 8;
constexpr std::int32_t NOOK_CELL = 8;  // hiding places in touching cells are one

// Rows of sky above the map, over which players pass to the other side.
constexpr std::int32_t SKY_ROWS = 40;
// The indestructible border: it makes this many pixels on every side solid,
// and nobody passes over the map.
constexpr std::int32_t BORDER = 8;

// The thing in the middle: where to look for it, and how far it may reach.
constexpr std::int32_t MIDDLE_LEFT = 806;
constexpr std::int32_t MIDDLE_RIGHT = 1113;
constexpr std::int32_t MIDDLE_TOP_REACH = 192;
constexpr std::int32_t MIDDLE_REACH = 307;
constexpr std::int32_t BESIDE_FROM = 139;
constexpr std::int32_t BESIDE_TO = 382;
constexpr std::int32_t BESIDE_STEP = 8;

bool any_land(const Mask& land, const Box& box) {
    for (std::int32_t y = box.top; y < box.bottom; ++y) {
        if (std::ranges::contains(land.span(y, box.left, box.right), std::uint8_t{1})) {
            return true;
        }
    }

    return false;
}

std::int64_t columns_with_land(const Mask& land, std::int32_t top, std::int32_t bottom) {
    std::int64_t found = 0;

    for (std::int32_t x = 0; x < land.width(); ++x) {
        found += any_land(land, {x, top, x + 1, bottom}) ? 1 : 0;
    }

    return found;
}

std::int64_t rows_with_land(const Mask& land, std::int32_t left, std::int32_t right) {
    std::int64_t found = 0;

    for (std::int32_t y = 0; y < land.height(); ++y) {
        found += any_land(land, {left, y, right, y + 1}) ? 1 : 0;
    }

    return found;
}

struct Outline {
    std::int64_t length = 0;
    std::int64_t straight = 0;

    void add(std::int32_t stretch) {
        length += stretch;
        straight += stretch >= STRAIGHT ? stretch : 0;
    }
};

// Adds the edges between each line and the next, on both sides of the land.
template <typename At>
void add_edges(Outline& outline, std::int32_t lines, std::int32_t length, const At& at) {
    for (std::int32_t line = 0; line + 1 < lines; ++line) {
        std::int32_t starts = 0;
        std::int32_t ends = 0;

        for (std::int32_t along = 0; along < length; ++along) {
            // -1 where the land ends on this line, 1 where it starts on the next.
            const std::int32_t change = (at(line + 1, along) ? 1 : 0) - (at(line, along) ? 1 : 0);

            if (change == 1) {
                ++starts;
            } else {
                outline.add(starts);
                starts = 0;
            }

            if (change == -1) {
                ++ends;
            } else {
                outline.add(ends);
                ends = 0;
            }
        }

        outline.add(starts);
        outline.add(ends);
    }
}

Share rope_share(const Mask& land) {
    Mask cells(land.width() / ROPE_CELL, land.height() / ROPE_CELL);

    for (std::int32_t y = 0; y < cells.height(); ++y) {
        for (std::int32_t x = 0; x < cells.width(); ++x) {
            std::int32_t inside = 0;

            for (std::int32_t row = y * ROPE_CELL; row < (y + 1) * ROPE_CELL; ++row) {
                const auto part = land.span(row, x * ROPE_CELL, (x + 1) * ROPE_CELL);
                inside = std::accumulate(part.begin(), part.end(), inside);
            }

            cells.set(x, y, inside >= ROPE_CELL_LAND);
        }
    }

    const auto hits_land = [&](std::int32_t x, std::int32_t y, const Direction& direction) {
        for (std::int64_t step = 1; step <= ROPE_LENGTH / ROPE_CELL; ++step) {
            const std::int64_t at_x = x + ((direction.across * step + ROPE_ONE / 2) >> ROPE_BITS);
            const std::int64_t at_y = y + ((-direction.up * step + ROPE_ONE / 2) >> ROPE_BITS);

            // The rope only goes up and away, so it never comes back.
            if (at_x < 0 || at_x >= cells.width() || at_y < 0) {
                return false;
            }

            if (cells.at(static_cast<std::int32_t>(at_x), static_cast<std::int32_t>(at_y))) {
                return true;
            }
        }

        return false;
    };
    std::size_t open = 0;
    Share share{.part = 0, .whole = 0};

    for (std::int32_t y = 0; y < cells.height(); ++y) {
        for (std::int32_t x = 0; x < cells.width(); ++x) {
            if (cells.at(x, y)) {
                continue;
            }

            ++open;

            if (open % ROPE_STRIDE != 1) {
                continue;
            }

            ++share.whole;
            share.part += std::ranges::any_of(ROPE_DIRECTIONS,
                                              [&](const Direction& direction) { return hits_land(x, y, direction); })
                              ? 1
                              : 0;
        }
    }

    share.whole = std::max<std::int64_t>(share.whole, 1);
    return share;
}

bool hidden_at(const Mask& land, std::int32_t middle, std::int32_t feet) {
    if (!any_land(land, {middle, std::max(feet - ROOF_TO, 0), middle + 1, feet - ROOF_FROM + 1})) {
        return false;
    }

    const std::int32_t row = feet - WALL_ABOVE_FEET;
    return any_land(land, {std::max(middle - WALL_TO, 0), row, middle - WALL_FROM + 1, row + 1}) ||
           any_land(land, {middle + WALL_FROM, row, std::min(middle + WALL_TO + 1, land.width()), row + 1});
}

std::int64_t count_nooks(const Mask& land) {
    const Mask places = places_for(land, WORM_BOX);
    Mask cells(land.width() / NOOK_CELL, land.height() / NOOK_CELL);

    for (std::int32_t y = 0; y + 1 < places.height(); ++y) {
        for (std::int32_t x = 0; x < places.width(); ++x) {
            if (!places.at(x, y) || places.at(x, y + 1)) {
                continue;
            }

            const std::int32_t feet = y + WORM_BOX.height - 1;
            const std::int32_t middle = x + WORM_BOX.width / 2;

            if (hidden_at(land, middle, feet)) {
                cells.set(middle / NOOK_CELL, feet / NOOK_CELL);
            }
        }
    }

    // A nook is at least two cells wide.
    const Regions regions(cells, Neighbours::SIDES_AND_CORNERS);
    std::vector<std::int32_t> first(std::size_t{regions.count()} + 1, cells.width());
    std::vector<std::int32_t> last(std::size_t{regions.count()} + 1, 0);

    for (std::int32_t y = 0; y < cells.height(); ++y) {
        for (std::int32_t x = 0; x < cells.width(); ++x) {
            const std::uint32_t region = regions.at(x, y);
            first[region] = std::min(first[region], x);
            last[region] = std::max(last[region], x);
        }
    }

    std::int64_t nooks = 0;

    for (std::size_t region = 1; region < first.size(); ++region) {
        nooks += last[region] > first[region] ? 1 : 0;
    }

    return nooks;
}

Mask with_border(Mask land) {
    for (std::int32_t y = 0; y < land.height(); ++y) {
        const bool end = y < BORDER || y >= land.height() - BORDER;
        std::ranges::fill(land.span(y, 0, end ? land.width() : BORDER), std::uint8_t{1});
        std::ranges::fill(land.span(y, land.width() - BORDER, land.width()), std::uint8_t{1});
    }

    return land;
}

// The crates that land where a worm from the main open space cannot get, with
// `sky` rows to pass through above the map.
std::int64_t shut_in_crates(const Mask& land, const CrateLandings& landings, std::int32_t sky) {
    Mask with_sky(land.width(), land.height() + sky);

    for (std::int32_t y = 0; y < land.height(); ++y) {
        std::ranges::copy(land.span(y, 0, land.width()), with_sky.span(y + sky, 0, land.width()).begin());
    }

    const Mask places = places_for(with_sky, WORM_BOX);
    const Regions regions(places, Neighbours::SIDES);
    std::vector<std::int64_t> sizes(std::size_t{regions.count()} + 1);

    for (std::int32_t y = sky; y < places.height(); ++y) {
        for (std::int32_t x = 0; x < places.width(); ++x) {
            ++sizes[regions.at(x, y)];
        }
    }

    sizes[0] = 0;
    const auto main_region = static_cast<std::uint32_t>(std::ranges::max_element(sizes) - sizes.begin());
    std::int64_t shut_in = 0;

    for (const CrateLanding& spot : landings.spots) {
        const std::uint32_t region = regions.at(spot.x - WORM_BOX.width / 2, spot.y - WORM_BOX.height + sky);
        shut_in += region != main_region ? spot.crates : 0;
    }

    return shut_in;
}

// The open width at the top of one half, seen from the middle outwards.
template <typename At>
std::int64_t open_sky(const At& roofed) {
    std::int32_t from = MIDDLE_TOP_REACH;

    while (from < MIDDLE && roofed(from)) {
        ++from;
    }

    std::int32_t to = from;

    while (to < MIDDLE && !roofed(to)) {
        ++to;
    }

    return to - from;
}

// The open width beside the middle thing in one row of one half.
template <typename At>
std::int64_t open_beside(const At& solid) {
    std::int32_t from = MIDDLE_REACH - 1;

    while (from > 0 && !solid(from)) {
        --from;
    }

    ++from;
    std::int32_t to = from;

    while (to < MIDDLE && !solid(to)) {
        ++to;
    }

    return to - from;
}

std::int64_t median(std::vector<std::int64_t> values) {
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::ranges::nth_element(values, middle);
    return *middle;
}

}  // namespace

LandMeasures::LandMeasures(const Mask& land) {
    const Mask closed = close_narrow_gaps(land);
    measure_frame(closed);
    measure_outline(closed);
    measure_crates(closed);
    measure_middle(closed);
    const Share rope = rope_share(closed);
    set(Measure::ROPE, rope.part, rope.whole);
    set(Measure::NOOKS, count_nooks(closed));
}

void LandMeasures::set(Measure measure, std::int64_t part, std::int64_t whole) {
    shares_[static_cast<std::size_t>(measure)] = {.part = part, .whole = whole};
}

void LandMeasures::measure_frame(const Mask& land) {
    set(Measure::LAND, std::ranges::count(land.cells(), std::uint8_t{1}), std::int64_t{MAP_WIDTH} * MAP_HEIGHT);
    set(Measure::ROOF, columns_with_land(land, 0, FRAME_BAND), MAP_WIDTH);
    set(Measure::FLOOR, columns_with_land(land, MAP_HEIGHT - FRAME_BAND, MAP_HEIGHT), MAP_WIDTH);
    set(Measure::LEFT_WALL, rows_with_land(land, 0, FRAME_SIDE), MAP_HEIGHT);
    set(Measure::RIGHT_WALL, rows_with_land(land, MAP_WIDTH - FRAME_SIDE, MAP_WIDTH), MAP_HEIGHT);
}

void LandMeasures::measure_outline(const Mask& land) {
    Outline outline;
    add_edges(outline, land.height(), land.width(), [&](std::int32_t y, std::int32_t x) { return land.at(x, y); });
    add_edges(outline, land.width(), land.height(), [&](std::int32_t x, std::int32_t y) { return land.at(x, y); });
    set(Measure::OUTLINE, outline.length);
    set(Measure::STRAIGHT_EDGES, outline.straight, std::max<std::int64_t>(outline.length, 1));
}

void LandMeasures::measure_crates(const Mask& land) {
    const CrateLandings landings = find_crate_landings(land);
    const std::vector<std::int64_t> ledges = crates_by_ledge(landings);
    const std::int64_t crates = std::max<std::int64_t>(landings.crates, 1);
    set(Measure::LEDGES,
        std::ranges::count_if(ledges, [&](std::int64_t ledge) { return ledge * CRATES_PER_LEDGE >= crates; }));
    const auto busiest = std::span(ledges).first(std::min(BUSIEST, ledges.size()));
    set(Measure::BUSIEST_LEDGES, std::accumulate(busiest.begin(), busiest.end(), std::int64_t{0}), crates);

    std::array<std::int64_t, FIFTHS> fifths{};
    std::array<std::int64_t, THIRDS> thirds{};

    for (const CrateLanding& spot : landings.spots) {
        fifths[static_cast<std::size_t>(spot.x * FIFTHS / MAP_WIDTH)] += spot.crates;
        thirds[static_cast<std::size_t>(spot.y * THIRDS / MAP_HEIGHT)] += spot.crates;
    }

    set(Measure::EMPTIEST_FIFTH, std::ranges::min(fifths), crates);
    set(Measure::UPPER_THIRD, thirds.front(), crates);
    set(Measure::LOWER_THIRD, thirds.back(), crates);
    set(Measure::OVER_WATER, landings.over_water, std::max<std::int64_t>(landings.crates + landings.over_water, 1));
    set(Measure::SHUT_IN, shut_in_crates(land, landings, SKY_ROWS), crates);

    const Mask bordered = close_narrow_gaps(with_border(land));
    const CrateLandings within = find_crate_landings(bordered);
    set(Measure::SHUT_IN_BORDER, shut_in_crates(bordered, within, 0), std::max<std::int64_t>(within.crates, 1));
}

void LandMeasures::measure_middle(const Mask& land) {
    std::int32_t top = MAP_HEIGHT;
    std::int64_t rows = 0;

    for (std::int32_t y = 0; y < MAP_HEIGHT; ++y) {
        if (any_land(land, {MIDDLE_LEFT, y, MIDDLE_RIGHT, y + 1})) {
            top = std::min(top, y);
            ++rows;
        }
    }

    set(Measure::MIDDLE_TOP, MAP_HEIGHT - top, MAP_HEIGHT);
    set(Measure::MIDDLE, rows, MAP_HEIGHT);

    // Each half from the middle outwards.
    const auto left = [](std::int32_t out) { return MIDDLE - 1 - out; };
    const auto right = [](std::int32_t out) { return MIDDLE + out; };
    const auto roofed = [&](std::int32_t x) { return any_land(land, {x, 0, x + 1, FRAME_BAND}); };
    set(Measure::SKY,
        std::min(open_sky([&](std::int32_t out) { return roofed(left(out)); }),
                 open_sky([&](std::int32_t out) { return roofed(right(out)); })),
        MAP_WIDTH);

    std::vector<std::int64_t> beside_left;
    std::vector<std::int64_t> beside_right;

    for (std::int32_t y = BESIDE_FROM; y < BESIDE_TO; y += BESIDE_STEP) {
        beside_left.push_back(open_beside([&](std::int32_t out) { return land.at(left(out), y); }));
        beside_right.push_back(open_beside([&](std::int32_t out) { return land.at(right(out), y); }));
    }

    set(Measure::BESIDE, std::min(median(std::move(beside_left)), median(std::move(beside_right))), MAP_WIDTH);
}

}  // namespace wh::shopper_map_generator
