// SPDX-License-Identifier: GPL-3.0-or-later
// The Axe (aim style 4, type 18): its shot puts the worm in state AXE, which
// plays the swing's three animations; while the second plays the axe strikes
// what rests ahead of the worm.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// Every frame of state AXE.
void tick_axe(Worm& worm, MatchDelivery& delivery);

}  // namespace wh::sim
