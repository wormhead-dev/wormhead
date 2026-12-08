// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's body animation: the sprite it plays and a
// 16.16 value that moves through the sprite's frames, with a ring of sixteen
// queued sprites to play next. The worm rules read the value to time their
// states: a jump leaves the ground when its wind-up animation has run.
#pragma once

#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/worm.hh>

#include <cstdint>

namespace wh::sim {

struct AnimationFrame {
    std::int32_t glyph;  // the sprite, with flags above its low 16 bits
    std::int32_t value;
};

// The frame the animation shows.
[[nodiscard]] AnimationFrame animation_frame(const AnimationBlock& animation);

// Moves the value on by `delta` in the sprite's time, and when the
// value leaves its frame while something is queued, starts the queued sprite
// with the time the step took.
void advance_animation(AnimationBlock& animation, std::int32_t delta, MatchState& match);

// Sets the value, unless the sprite is animating.
void set_animation_value(AnimationBlock& animation, std::int32_t value);

// Stops and empties the queue.
void reset_animation(AnimationBlock& animation);

// Queues a sprite to start at `start`; it plays at once when
// nothing is playing. The sprite's timing comes from the game data.
void queue_animation(AnimationBlock& animation, std::int32_t glyph, std::int32_t start, MatchState& match);

// Queues a sprite from its start.
inline void queue_animation(AnimationBlock& animation, std::int32_t glyph, MatchState& match) {
    queue_animation(animation, glyph, 0, match);
}

}  // namespace wh::sim
