// SPDX-License-Identifier: GPL-3.0-or-later
// The bubble a sunk object lets go: the object
// draws the second generator for its look and the frontend keeps the
// bubble.
#pragma once

#include <match/draws.hh>
#include <match/handlers.hh>

#include <wh/sim/events/effects_thrown.hh>

namespace wh::sim {

// `bubble`'s place, speed and sizing; the water line and the generator are
// the match's.
inline void release_bubble(MatchDelivery& delivery, BubbleReleased bubble) {
    MatchState& match = delivery.context();
    bubble.water_line = match.data.frame.water_level;
    bubble.secondary_random = match.data.random.secondary_random;
    delivery.emit(bubble);
    draw_secondary_random(match);
}

}  // namespace wh::sim
