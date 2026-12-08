// SPDX-License-Identifier: GPL-3.0-or-later
// A chat line, command 15, as the engine takes it
// (the queued message, which shows it through and may ring the
// phone). The manager never takes it.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct ChatLine {
    static constexpr MessageId ID = MessageId::CHAT;
    std::int32_t sender = 0;    // [0]: the player who wrote it
    std::int32_t shown_as = 0;  // [1]: the player it is shown as from
    // [2]: whom it is for: negative for everyone, 16 to 21 a group, -2 an
    // action, else a player. The text follows.
    std::int32_t target = 0;
    friend bool operator==(const ChatLine&, const ChatLine&) = default;
};

static_assert(sizeof(ChatLine) == 12 && offsetof(ChatLine, shown_as) == 4 && offsetof(ChatLine, target) == 8);
static_assert(WordLayout<ChatLine> && MessageType<ChatLine>);

}  // namespace wh::sim
