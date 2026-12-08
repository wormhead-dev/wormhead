// SPDX-License-Identifier: GPL-3.0-or-later
// The match's two short countdowns: the physics countdown (the frames of
// physics still to run) and the loss-of-control timer. Anything
// still moving keeps both at 12 frames; a turn cannot hand over while
// they run.
#pragma once

#include <wh/sim/state/match_state.hh>

namespace wh::sim {

// The physics countdown(12): each is raised to 12 unless it has been held
// below -12.
inline void keep_physics_running(MatchState& match) {
    if (match.data.frame.physics_countdown >= -12) {
        match.data.frame.physics_countdown = 12;
    }

    if (match.transient.lose_control_timer >= -12) {
        match.transient.lose_control_timer = 12;
    }
}

}  // namespace wh::sim
