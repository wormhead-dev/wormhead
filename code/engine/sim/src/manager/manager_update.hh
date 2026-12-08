// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own work at the end of each frame.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

void update_turn(Manager& manager, MatchDelivery& delivery);

}  // namespace wh::sim
