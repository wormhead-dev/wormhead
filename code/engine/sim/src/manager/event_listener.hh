// SPDX-License-Identifier: GPL-3.0-or-later
// Which messages an event listener passes on to its children.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/state/event_listener.hh>

namespace wh::sim {

// Every message numbered 98 or more (a signed compare), and the others whose
// byte in the listener's set is not 0 (the manager's listener's handler).
[[nodiscard]] bool passes_on(const EventListener& listener, MessageId id);

}  // namespace wh::sim
