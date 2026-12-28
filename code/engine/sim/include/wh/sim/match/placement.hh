// SPDX-License-Identifier: GPL-3.0-or-later
// Where the team's cursor puts the worm it moves with the Teleport, or a worm
// waiting to be placed: the worm's clear spot as
// the team's cursor and weapon commands asks it on a click (flag 3),
// which moves the cursor there. Of the points within 16 pixels of the
// cursor's pixel, nearest first, the one where the worm fits (its fit query)
// at the least cost: its distance in steps, 4 more when the worm would fit a
// pixel lower too, nothing for the pixel itself. None below the lowest place
// a worm may be put; no point in a bordered map's top 8 rows or, on a map
// whose top blocks worms, within 8 pixels of its sides or of the water. The
// worm's query leaves the match's collision cache and overlap flags as
// WA.exe's broad phase leaves them, so the engine asks it of the match itself
// once the producers are done (probe_placement); the producers, which only
// read the match, ask placement_spot, which asks it of a copy.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/stage/object_id.hh>
#include <wh/sim/state/match_state.hh>

#include <optional>

namespace wh::sim {

inline constexpr std::int32_t MANUAL_PLACEMENT_TIME_MS = 10000;

// A click's probe: the team's worm and the cursor, 16.16.
struct PlacementProbe {
    ObjectId worm = NO_OBJECT;
    math::Fixed x;
    math::Fixed y;

    friend bool operator==(const PlacementProbe&, const PlacementProbe&) = default;
};

struct PlacementSpot {
    math::Fixed x;
    math::Fixed y;

    friend bool operator==(const PlacementSpot&, const PlacementSpot&) = default;
};

// Where the worm goes; nothing when it fits nowhere near, or the probe's
// worm is not a worm.
[[nodiscard]] std::optional<PlacementSpot> placement_spot(const MatchState& match, const PlacementProbe& probe);

// The same, asked of the match itself, which keeps what the query leaves.
std::optional<PlacementSpot> probe_placement(MatchState& match, const PlacementProbe& probe);

}  // namespace wh::sim
