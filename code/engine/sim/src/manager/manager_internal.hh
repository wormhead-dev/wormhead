// SPDX-License-Identifier: GPL-3.0-or-later
// The manager handler's base that a turn policy can pass a message on to.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

void receive_base(Manager& manager, const Message& message, MatchDelivery& delivery);

}  // namespace wh::sim
