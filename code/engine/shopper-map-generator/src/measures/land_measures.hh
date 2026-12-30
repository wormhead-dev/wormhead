// SPDX-License-Identifier: GPL-3.0-or-later
// Measures what matters for playing on a map: how closed its frame is, how
// straight its edges are, where crates land and where a worm can hide.
#pragma once

#include <drawing/mask.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::shopper_map_generator {

enum class Measure : std::uint8_t {
    LAND,             // the map's share that is land
    STRAIGHT_EDGES,   // the outline's share in straight stretches
    OUTLINE,          // the outline's length in pixels
    ROOF,             // the share of the width with land at the top
    FLOOR,            // and at the bottom
    LEFT_WALL,        // the share of the height with land at the left
    RIGHT_WALL,       // and at the right
    LEDGES,           // ledges that get a fair number of crates
    NOOKS,            // places to hide, with a roof and a wall near by
    BUSIEST_LEDGES,   // the crates' share that lands on the three busiest ledges
    EMPTIEST_FIFTH,   // the crates' share in the fifth of the width with the fewest
    UPPER_THIRD,      // the crates' share in the top third
    LOWER_THIRD,      // and in the bottom third
    OVER_WATER,       // the share of the free places that are above open water
    ROPE,             // the open air's share with land in the rope's reach
    SHUT_IN,          // the crates' share a worm in the open cannot get to
    SHUT_IN_BORDER,   // the same in a match with the indestructible border
    MIDDLE_TOP,       // how high the thing in the middle reaches, as a share
    MIDDLE,           // the share of the height it takes
    SKY,              // the open width beside its top, on the narrower side
    BESIDE,           // the open width beside it further down
};

inline constexpr std::size_t MEASURE_COUNT = 21;

// A measure as a fraction: a length or a count has a whole of 1.
struct Share {
    std::int64_t part = 0;
    std::int64_t whole = 1;
};

class LandMeasures {
public:
    // The land is as large as a generated map.
    explicit LandMeasures(const Mask& land);

    [[nodiscard]] Share of(Measure measure) const { return shares_[static_cast<std::size_t>(measure)]; }

private:
    void set(Measure measure, std::int64_t part, std::int64_t whole = 1);

    void measure_frame(const Mask& land);
    void measure_outline(const Mask& land);
    void measure_crates(const Mask& land);
    void measure_middle(const Mask& land);

    std::array<Share, MEASURE_COUNT> shares_{};
};

}  // namespace wh::shopper_map_generator
