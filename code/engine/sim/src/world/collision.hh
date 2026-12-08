// SPDX-License-Identifier: GPL-3.0-or-later
// Where entities may be (the collision test, and its users): every test asks
// which entity, if any, an entity's one-bit shape would overlap at a place. The
// landscape is an entity too (Layer::LANDSCAPE), whose shape is the landscape's
// collision mask.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// Whether shape `a`, its hotspot at pixel (ax, ay), overlaps shape `b` at
// (bx, by). Shapes are numbered as entity subtypes;
// a missing shape overlaps nothing.
[[nodiscard]] bool shapes_overlap(const MatchState& match, std::uint32_t a, std::int32_t ax, std::int32_t ay,
                                  std::uint32_t b, std::int32_t bx, std::int32_t by);

// The first entity, from layer 0 up, whose shape `self` with `shape` at
// (x, y) overlaps, among the layers set in `layers`; no_object when none.
// Entities that already overlap `self` where it is now are passed through.
[[nodiscard]] ObjectId find_collision(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y,
                                      std::uint32_t shape, std::uint32_t layers);

// The first targetable entity, from layer 0 up among the layers set in
// `layers`, that shape `shape` at (x, y) overlaps; no_object when none.
// Unlike find_collision no entity is left out, not even the asking one,
// and phasing passes nothing through.
[[nodiscard]] ObjectId probe_shape(const MatchState& match, std::uint32_t shape, math::Fixed x, math::Fixed y,
                                   std::uint32_t layers);

// Works out again which entities the entity overlaps where it is, unless it
// was the last one asked about and has not moved.
void refresh_overlaps(MatchState& match, ObjectId self);

// With the entity's own shape and layers.
[[nodiscard]] ObjectId find_collision_at(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y);

// Moves the entity to (x, y) when nothing is in the way there.
bool move_to(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y);

// Whether (x, y) is free; by the rules tested by moving there and
// back.
[[nodiscard]] bool probe_position(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y);

enum class Slide {
    BLOCKED,  // nothing within reach: neither moved
    MOVED,    // x moved, y climbed or dropped to the ground
    FALLING,  // x moved, no ground within reach below
};

// A step of `dx` along the ground, climbing or dropping up to `max_steps`
// pixels. Moves x and y in place.
Slide slide_x(MatchState& match, ObjectId self, math::Fixed dx, math::Fixed& x, math::Fixed& y, std::int32_t max_steps);

// The ground's slope under (x, y): the average height step over up to three
// pixels each side, or nothing when nothing solid is a pixel below.
[[nodiscard]] std::optional<std::int32_t> ground_slope(MatchState& match, ObjectId self, math::Fixed x, math::Fixed y,
                                                       std::int32_t max_steps);

// The side a moving entity ran into another on, NONE when it hit nothing. A
// shot's bounce_directions has bit 1 << side for each side it bounces off.
enum class HitSide : std::int32_t {
    NONE = 0,
    UP = 1,
    RIGHT = 2,
    DOWN = 3,
    LEFT = 4,
};

// Moves the entity along its speed for the part of the step `time_left`
// (16.16) holds, stopping at the first hit. Returns what it hit, with the
// side it was hit on, and leaves the time the move did not use.
struct Hit {
    ObjectId other = NO_OBJECT;
    HitSide direction = HitSide::NONE;
};

Hit move_along_speed(MatchState& match, ObjectId self, std::int32_t& time_left);

// Moves an entity to another layer of the world: it goes to the end of
// both the layer's list and the list of all entities.
void change_layer(MatchState& match, ObjectId self, Layer to);

}  // namespace wh::sim
