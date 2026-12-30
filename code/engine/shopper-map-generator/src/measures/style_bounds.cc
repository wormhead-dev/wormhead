// SPDX-License-Identifier: GPL-3.0-or-later
// The bounds of each style's measures. They come from real maps players made,
// 171 Shopper maps sorted by style and 98 Fly maps: each bound is as wide as
// it takes for six in seven maps to pass bounds set from the others.
#include <measures/style_bounds.hh>

#include <measures/land_measures.hh>

#include <wh/shopper_map_generator/shopper_map.hh>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <span>

namespace wh::shopper_map_generator {

namespace {

// Bounds are in 1/10000.
constexpr std::int64_t BOUND_WHOLE = 10000;
constexpr std::int64_t NO_LEAST = 0;
constexpr std::int64_t NO_MOST = std::numeric_limits<std::int32_t>::max();

struct Bound {
    Measure measure = Measure::LAND;
    std::int64_t least = NO_LEAST;
    std::int64_t most = NO_MOST;
};

constexpr Bound CITY_BOUNDS[] = {
    {Measure::LAND, 1995, 5836},
    {Measure::STRAIGHT_EDGES, 903, NO_MOST},
    {Measure::OUTLINE, 142822126, 290001813},
    {Measure::ROOF, 4143, NO_MOST},
    {Measure::FLOOR, 8797, NO_MOST},
    {Measure::LEFT_WALL, 7591, NO_MOST},
    {Measure::RIGHT_WALL, 8156, NO_MOST},
    {Measure::LEDGES, 162388, 503371},
    {Measure::NOOKS, 118704, NO_MOST},
    {Measure::BUSIEST_LEDGES, NO_LEAST, 4412},
    {Measure::EMPTIEST_FIFTH, 740, NO_MOST},
    {Measure::UPPER_THIRD, NO_LEAST, 3470},
    {Measure::LOWER_THIRD, 3803, 8506},
    {Measure::OVER_WATER, NO_LEAST, 195},
    {Measure::ROPE, 8168, NO_MOST},
};

constexpr Bound ROOMS_BOUNDS[] = {
    {Measure::LAND, 865, 3498},
    {Measure::STRAIGHT_EDGES, 2810, NO_MOST},
    {Measure::OUTLINE, 157103704, 349184505},
    {Measure::ROOF, 7323, NO_MOST},
    {Measure::FLOOR, 1907, NO_MOST},
    {Measure::LEFT_WALL, 7648, NO_MOST},
    {Measure::RIGHT_WALL, 7617, NO_MOST},
    {Measure::LEDGES, 144349, 747429},
    {Measure::NOOKS, 98696, NO_MOST},
    {Measure::BUSIEST_LEDGES, NO_LEAST, 8426},
    {Measure::EMPTIEST_FIFTH, 1368, NO_MOST},
    {Measure::UPPER_THIRD, 161, 2738},
    {Measure::LOWER_THIRD, 3646, 7960},
    {Measure::OVER_WATER, NO_LEAST, 15657},
    {Measure::ROPE, 8877, NO_MOST},
};

constexpr Bound PLATFORMS_BOUNDS[] = {
    {Measure::LAND, 1702, 4268},
    {Measure::STRAIGHT_EDGES, 3085, NO_MOST},
    {Measure::OUTLINE, 163736296, 340096294},
    {Measure::ROOF, 4725, NO_MOST},
    {Measure::FLOOR, 6340, NO_MOST},
    {Measure::LEFT_WALL, 6926, NO_MOST},
    {Measure::RIGHT_WALL, 6463, NO_MOST},
    {Measure::LEDGES, 284187, 671832},
    {Measure::NOOKS, 165313, NO_MOST},
    {Measure::BUSIEST_LEDGES, NO_LEAST, 5439},
    {Measure::EMPTIEST_FIFTH, 1073, NO_MOST},
    {Measure::UPPER_THIRD, 567, 2739},
    {Measure::LOWER_THIRD, 3575, 7153},
    {Measure::OVER_WATER, NO_LEAST, 1990},
    {Measure::ROPE, 8881, NO_MOST},
};

constexpr Bound FLY_BOUNDS[] = {
    {Measure::LAND, 648, 4948},
    {Measure::OUTLINE, 84791087, 332074905},
    {Measure::ROOF, 291, NO_MOST},
    {Measure::FLOOR, 6971, NO_MOST},
    {Measure::LEFT_WALL, 5301, NO_MOST},
    {Measure::RIGHT_WALL, 5739, NO_MOST},
    {Measure::LEDGES, 122634, 491685},
    {Measure::NOOKS, 31636, NO_MOST},
    {Measure::BUSIEST_LEDGES, NO_LEAST, 9378},
    {Measure::EMPTIEST_FIFTH, 562, NO_MOST},
    {Measure::UPPER_THIRD, 68, 2014},
    {Measure::LOWER_THIRD, 4278, 9465},
    {Measure::OVER_WATER, NO_LEAST, 3039},
    {Measure::ROPE, 5622, NO_MOST},
    {Measure::MIDDLE_TOP, 7126, NO_MOST},
    {Measure::MIDDLE, 5649, NO_MOST},
    {Measure::SKY, 433, NO_MOST},
    {Measure::BESIDE, 1391, NO_MOST},
};

// One crate in a hundred may land where a worm cannot get to it, whether or
// not the match has the indestructible border: it is chosen apart from the
// land, and can change after it.
constexpr Bound SHUT_IN_BOUNDS[] = {
    {Measure::SHUT_IN, NO_LEAST, 100},
    {Measure::SHUT_IN_BORDER, NO_LEAST, 100},
};

std::span<const Bound> bounds_of(ShopperStyle style) {
    switch (style) {
    case ShopperStyle::ROOMS:
        return ROOMS_BOUNDS;
    case ShopperStyle::PLATFORMS:
        return PLATFORMS_BOUNDS;
    case ShopperStyle::FLY:
        return FLY_BOUNDS;
    default:  // ShopperStyle::CITY
        return CITY_BOUNDS;
    }
}

bool keeps(const LandMeasures& measures, const Bound& bound) {
    const Share share = measures.of(bound.measure);
    const std::int64_t part = share.part * BOUND_WHOLE;
    return part >= bound.least * share.whole && part <= bound.most * share.whole;
}

}  // namespace

bool keeps_style_bounds(const LandMeasures& measures, ShopperStyle style) {
    const auto kept = [&](const Bound& bound) { return keeps(measures, bound); };
    return std::ranges::all_of(SHUT_IN_BOUNDS, kept) && std::ranges::all_of(bounds_of(style), kept);
}

}  // namespace wh::shopper_map_generator
