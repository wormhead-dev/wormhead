// SPDX-License-Identifier: GPL-3.0-or-later
// An entity on a line (the Ninja Rope's, the Bungee's). While
// projectile_physics is set the entity hangs from the anchor (arc_a, arc_b)
// on a line of arc_steps segments of 8 pixels, arc_phase long (16.16). Each
// segment turns from the one before by its step's angle_change; a step's flag
// marks where the line wraps round the landscape. The entity swings on the
// free part, from the last wrap to its end, and its physics walks that swing
// instead of moving along its speed.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The most steps a line has: its buffer's 0x200 bytes.
inline constexpr std::int32_t MAX_LINE_STEPS = 0x200 / 8;

// One segment as the game lays the line out (28 bytes each).
struct LineSegment {
    std::int32_t x;           // its start, 16.16
    std::int32_t y;
    std::int32_t heading;     // the turns of it and of every segment before it
    std::int32_t sine;        // of the heading
    std::int32_t neg_cosine;
    std::int32_t end_x;       // 8 pixels on
    std::int32_t end_y;
};

// The game's layout of the line, which the walk and the hold check read.
struct LinePlan {
    std::array<LineSegment, MAX_LINE_STEPS> segments{};
    std::int32_t heading = 0;      // every turn added up, the free part's heading
    std::int32_t free_length = 0;  // the free part's length, 16.16
    std::int32_t free_index = 0;   // the segment the free part starts at
};

[[nodiscard]] LinePlan plan_line(const EntityBase& entity);

// The line lost its hold: its anchor, or the landscape just past one of
// its wraps, is no longer solid. From logic version 107; from 114 a worm
// on the Bungee is not asked about its anchor.
[[nodiscard]] bool lost_hold(const MatchState& match, ObjectId self, const EntityBase& entity, const LinePlan& plan);

// One walk of the free part, in up to (speed / 1 pixel) + 1 steps of the
// time left. The line wraps where it meets the landscape and unwraps where
// the entity fits without the wrap. Returns what the entity ran into;
// `time_left` keeps the time not walked. With `part` (16.16, the draw-time
// advance's) only that part of the steps is walked, rounded, and a walk
// that stops early leaves in `part` what is left of it per step.
ObjectId walk_line(MatchState& match, ObjectId self, EntityBase& entity, const LinePlan& plan, std::int32_t& time_left,
                   std::int32_t* part = nullptr);

// The landscape's collision mask at the pixel;
// nothing outside it is solid.
[[nodiscard]] bool landscape_solid(const MatchState& match, std::int32_t x, std::int32_t y);

// The landscape's line test: steps from (x, y) by (dx, dy) up to `steps` times; the
// first step whose pixel is solid, or -1.
[[nodiscard]] std::int32_t cast_ray(const MatchState& match, std::int32_t x, std::int32_t y, std::int32_t dx,
                                    std::int32_t dy, std::int32_t steps);

// The entity hangs `length` (16.16) from (x, y),
// the line pointing at `angle`; false when that takes more than 64 steps
// (the length and the anchor are kept even then).
bool attach_line(MatchState& match, EntityBase& entity, std::int32_t x, std::int32_t y, std::int32_t length,
                 std::int32_t angle);

// The bounce test, a line's hold before logic version 35: the
// entity moves to each pixel around its place where it fits, row by row
// from the one above, left to right; from there, unless it already hangs
// from a line, it hangs from (x, y) when that is 10 pixels away or more: at
// that length if it fits there, else a pixel nearer. The first that fits
// attaches the line (attach_line's result); with none the entity goes back
// to its place if it fits there, and false.
bool hold_line_around(MatchState& match, ObjectId self, std::int32_t x, std::int32_t y);

// The line takes length `length` (16.16) if the entity fits at its new end;
// the entity moves there and its speed scales with the length.
bool set_line_length(MatchState& match, ObjectId self, std::int32_t length);

// The physics' step for an entity on a line (the game's branch): the hold
// is checked, then the entity swings along its free part in up to ten
// walks, wrapping and unwrapping round the landscape as it goes.
void swing_on_line(MatchDelivery& delivery, ObjectId self);

}  // namespace wh::sim
