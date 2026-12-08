// SPDX-License-Identifier: GPL-3.0-or-later
// Messages whose words are the worm they are about: its team and its slot.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

template <MessageId Id>
struct WormMessage {
    static constexpr MessageId ID = Id;
    std::int32_t team = 0;  // [0] 1..6
    std::int32_t worm = 0;  // [1] 1..8
    friend bool operator==(const WormMessage&, const WormMessage&) = default;
};

// Message KEY_PRESSED: any key of the turn's player.
using KeyPressed = WormMessage<MessageId::KEY_PRESSED>;
// Message SWITCH_WORM: the team's next worm takes the turn.
using SwitchWorm = WormMessage<MessageId::SWITCH_WORM>;

static_assert(sizeof(KeyPressed) == 8 && offsetof(KeyPressed, worm) == 4);
static_assert(WordLayout<KeyPressed> && MessageType<KeyPressed>);

}  // namespace wh::sim
