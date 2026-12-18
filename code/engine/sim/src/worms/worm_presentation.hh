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
// over. Under WORMHEAD's realtime rule the call-out comes with the worm's frame
// instead (idle_call_out): each machine's display ticks at its own pace, and
// every machine's match must step alike.
void present_worm(Worm& worm, MatchDelivery& delivery);

// The worm's frame under WORMHEAD's realtime rule: a worm idle with its turn
// for 500 frames shows its tags and calls out as present_worm's would,
// whatever its tags show. Nothing without the rule.
void idle_call_out(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
