// SPDX-License-Identifier: GPL-3.0-or-later
// The Teleport, which also places a worm waiting above the map: where a worm
// fits, the cursor's probe (message TARGET_SCAN), the launch and the state the worm
// is gone in (111:).
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/messages/target_choice.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace wh::sim {

struct Clearance {
    math::Fixed x;
    math::Fixed y;
};

// The points a worm searches around a pixel (it builds them and their
// count into its block): every offset of -16..16 each way, x outer and y
// inner, sorted with the game's sort (wh/math/game_sort.hh) by their
// distance in steps, then the trailing ones further than 16 pixels left out.
// The sort's order of points at the same distance is the order they are
// tried.
struct SearchPoint {
    std::int8_t dx = 0;
    std::int8_t dy = 0;

    friend bool operator==(SearchPoint, SearchPoint) = default;
};

[[nodiscard]] std::span<const SearchPoint> search_points();

// Where the worm `self` fits at the pixel of (x, y): that pixel, or nothing
// when it is below the lowest place a worm may be put, in the border's top 8
// rows, near the map's sides or the water on a map whose top blocks worms,
// or where the worm would overlap something (the worm's fit query from
// logic version 364, its move there and back, before). Under rules 2
// to 30 the nearest point within 16 pixels that passes, in the order WA.exe
// sorts them; below 2, the pixel or the nearest of the 31 above or below.
[[nodiscard]] std::optional<Clearance> find_clearance(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y);

// Message TARGET_SCAN: command 50's target before the step, for a worm placed by
// hand on an old peer's match. The worm moves there and back (query
// 2001); only what the moves leave behind stays.
void probe_target(Worm& worm, const TargetScan& scan, MatchDelivery& delivery);

// The Teleport fires. A worm waiting to be placed is put at the target at
// once; any other leaves (state TELEPORTING).
void teleport(Worm& worm, MatchDelivery& delivery);

// State TELEPORTING's entry and its frame: the worm's record counts the teleport;
// half way through it arrives at the target, and at the end it stands.
void enter_teleporting(Worm& worm, MatchState& match);
void tick_teleporting(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
