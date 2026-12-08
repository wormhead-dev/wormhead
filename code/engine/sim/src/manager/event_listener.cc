// SPDX-License-Identifier: GPL-3.0-or-later
// The event listeners: four children of the manager that own the match's
// projectiles, crates and mines (0x19), visual effects (0x18), fire (0x17) and
// decor (0x1B), and pass on to them only the messages in their set
// (the manager's listener's handler).
#include <manager/event_listener.hh>

#include <match/handlers.hh>

#include <cassert>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

namespace {

constexpr std::int32_t ALWAYS_PASSED_FROM = 98;

}  // namespace

bool passes_on(const EventListener& listener, MessageId id) {
    const auto number = static_cast<std::int32_t>(id);
    assert(number >= 0);
    return number >= ALWAYS_PASSED_FROM || listener.passes[static_cast<std::size_t>(number)] != 0;
}

void receive(EventListener& listener, const Message& message, MatchDelivery& delivery) {
    if (passes_on(listener, message.id)) {
        delivery.forward(message);
    }
}

}  // namespace wh::sim
