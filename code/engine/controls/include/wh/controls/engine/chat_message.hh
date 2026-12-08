// SPDX-License-Identifier: GPL-3.0-or-later
// Command 15, a chat message, as the chat line sends it: its 296 bytes go to
// the engine's queue, over the network to every machine, and back to this one's
// chat panel. The simulation does not read it.
#pragma once

#include <wh/sim/messages/message.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::controls {

// Who a message is for besides a participant (0..12) or a group
// (ChatLine::first_group + 0..5).
enum class ChatAudience : std::int32_t {
    EVERYONE = -1,
    ACTION = -2,  // /me: "<name> <text>" to everyone
};

struct ChatMessage {
    static constexpr sim::MessageId ID = sim::MessageId::CHAT;
    static constexpr std::size_t TEXT_SIZE = 284;

    std::int32_t from = 0;   // the sender's participant
    std::int32_t shown = 0;  // whose name it shows: the sender, or -1 (/anon)
    std::int32_t to = 0;     // ChatAudience, a participant or a group
    std::array<char, TEXT_SIZE> text{};  // the internal charset, NUL-terminated
};

static_assert(sizeof(ChatMessage) == 296);

}  // namespace wh::controls
