// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's presentation tick (message PRESENTATION): the message the game's
// display sends once a display tick, between the engine's steps. It eases
// the worm's aim display and name tags, which a frontend draws; and, with
// them faded, it is where a worm idle with its turn for ten seconds says so
// and starts counting again, which the stream holds.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/worm.hh>

namespace wh::sim {

// The tags ease, the weapon icon's pop eases and, while it shows on the turn's worm,
// the tags' targets drop, the aim display eases; then a worm idle with its turn for
// 500 frames whose aim display or tags have faded out shows them again, and unless
// its turn is ending or its charge is held it calls out and its idle count starts
// over.
void present_worm(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
