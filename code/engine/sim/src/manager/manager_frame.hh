// SPDX-License-Identifier: GPL-3.0-or-later
// The manager's own frame work after message FRAME.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

void manager_frame_work(Manager& manager, MatchDelivery& delivery);

}  // namespace wh::sim
