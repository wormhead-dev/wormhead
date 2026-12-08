// SPDX-License-Identifier: GPL-3.0-or-later
// The camera's focus boxes as the match writes them (state/camera_focus.hh).
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// Why the camera looks somewhere, as the match's callers of name it (0 the
// most wanted).
enum class FocusReason : std::uint8_t {
    CURSOR = 0,  // the cursor of a team that shows it
    TURN_WORM = 1,        // the worm whose turn it is, on this machine's team
    MOVING_WORM = 2,
    WORM_OFF_MAP = 3,     // a worm past the map's sides or above it
    RESTING_WORM = 4,
    WEAPON = 5,           // a shot, an arrow, a mine, a Dragon Ball
    FIRE = 6,
    STRIKE = 7,           // a strike flying over
    WEAPON_OFF_MAP = 8,   // a shot or an arrow past the map's sides or above it
    DROWNING_WORM = 9,
    SUNK_WEAPON = 10,     // a shot, an arrow or a mine in the water
    OTHER_TURN_WORM = 11, // the worm whose turn it is, on another machine's team or in a replay
    MOVING_OBJECT = 12,   // a crate or an oil drum
    MOVING_GRAVESTONE = 13,
};

// The position extent: (x, y) grows `reason`'s box, unless an
// event holds the camera still.
void record_focus(MatchState& match, math::Fixed x, math::Fixed y, std::int32_t reason);
void record_focus(MatchState& match, math::Fixed x, math::Fixed y, FocusReason reason);

// A clearing's level that lets the camera look at every reason, and a
// reload's.
inline constexpr std::int32_t ALL_FOCUS_REASONS = static_cast<std::int32_t>(FOCUS_REASON_COUNT);

// A weapon in play records itself: in the water as sunk, past the map's
// sides or above it as off the map.
void record_weapon_focus(MatchState& match, math::Fixed x, math::Fixed y, bool drowned);

// Every box is cleared (only its used
// mark; its places stay), and a frontend hears the level.
void reset_focus(MatchDelivery& delivery, std::int32_t level);

// Each step's start: every box is cleared, the level kept.
void clear_focus(MatchState& match);

// The set box is (x, y).
void set_focus(MatchState& match, math::Fixed x, math::Fixed y);

// Half of a length in pixels, in 16.16, rounded toward zero as WA.exe halves the
// map's width and height for the camera.
[[nodiscard]] math::Fixed half_of_pixels(std::int32_t pixels);

// A worm above the lowest place a
// worm may be put records itself, by what it is doing.
void record_worm_focus(MatchState& match, const Worm& worm);

}  // namespace wh::sim
