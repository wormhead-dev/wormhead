// SPDX-License-Identifier: GPL-3.0-or-later
// What a crate holds: its contents' kind (crate.hh), what a worm that takes
// one reports (message CRATE_COLLECTED), and the crate's state.
#pragma once

#include <cstdint>

namespace wh::sim {

// What a crate holds (a worm reads it with the crate's contents query).
enum class CrateKind : std::int32_t {
    NONE = 0,
    WEAPON = 1,
    HEALTH = 2,
    TIMED = 3,      // a mission's, counting down to its explosion
    UTILITY = 4,    // a weapon crate whose weapon is 62..70
    WEAPONS = 5,    // what a team's last worm leaves: every weapon it had
};

// A crate's state.
enum class CrateState : std::int32_t {
    DROPPING = 100,   // falling before its parachute opens
    PARACHUTE = 101,
    SINKING = 102,
    BLOWING_UP = 103,
    FALLING = 104,    // no parachute
};

}  // namespace wh::sim
