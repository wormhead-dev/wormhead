// SPDX-License-Identifier: GPL-3.0-or-later
// The Fire Punch (aim style 4, type 1): its shot throws the worm upward in
// state FIRE_PUNCH; while it rises it strikes what rests within 16 x 30 pixels
// ahead of it and cuts the landscape's cut shape 3 out above it; once it
// comes to rest it recoils (state RECOIL).
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// State FIRE_PUNCH's entry: the worm rises at 6 pixels a frame times the
// a percentage the weapon's definition gives, cutting its way.
void enter_fire_punch(Worm& worm, MatchDelivery& delivery);

// The launch watch, every frame.
void tick_fire_punch(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
