// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/engine/chat_setup.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

namespace wh::controls {

namespace {

// Twelve F-key targets, then the participants' orders.
constexpr std::size_t ORDER_SLOTS = 12;
constexpr std::size_t FIRST_MARKER = 8;
constexpr std::int32_t MOST_LINES = ChatLine::MOST_LINES;
constexpr std::int32_t PINNED_DEFAULT = 7;
// The open lines for an option of 0.
constexpr std::int32_t TALL_DEFAULT = 10;
constexpr std::int32_t SHORT_DEFAULT = 7;
constexpr std::int32_t TALL_SCREEN = 600;

std::int32_t clamped(std::int32_t option, std::int32_t fewest) {
    if (option < fewest) {
        return fewest;
    }

    return std::min(option, MOST_LINES);
}

}  // namespace

std::array<std::int32_t, CHAT_ORDER_SLOTS> chat_orders(const ChatRoster& roster) {
    std::array<std::int32_t, CHAT_ORDER_SLOTS> orders{};
    orders.fill(-1);
    const auto participants = static_cast<std::int32_t>(roster.names.size());

    if (roster.ordered) {
        std::size_t order = 0;

        for (std::int32_t participant = 0; participant < participants; ++participant) {
            if (participant == roster.local) {
                continue;
            }

            // A thirteenth participant's order lies past both arrays.
            if (const std::size_t slot = ORDER_SLOTS + static_cast<std::size_t>(participant); slot < orders.size()) {
                orders.at(slot) = static_cast<std::int32_t>(order);
            }

            orders.at(order) = participant;
            ++order;
        }
    }

    std::size_t at = FIRST_MARKER;

    for (const std::int32_t marker : roster.markers) {
        if (at < orders.size()) {
            orders.at(at++) = marker;
        }
    }

    return orders;
}

std::int32_t screen_chat_lines(std::int32_t screen_height) {
    return screen_height >= TALL_SCREEN ? TALL_DEFAULT : SHORT_DEFAULT;
}

void set_up_chat(ChatLine& chat, const ChatOptions& options, const ChatRoster& roster, std::int32_t screen_height) {
    const auto orders = chat_orders(roster);
    std::copy_n(orders.begin(), chat.targets.size(), chat.targets.begin());

    const auto participants = static_cast<std::int32_t>(roster.names.size());
    std::int32_t fewest = participants;

    for (std::size_t index = FIRST_MARKER; index < orders.size() && orders.at(index) >= 0; ++index) {
        ++fewest;
    }

    fewest = std::max(fewest - 1, 1);
    chat.fewest_lines = fewest;
    chat.open_lines = options.open_lines != 0 ? clamped(options.open_lines, fewest) : screen_chat_lines(screen_height);
    chat.history_lines = options.history_lines == -1 ? PINNED_DEFAULT : clamped(options.history_lines, fewest);
    chat.open_lines = std::max(chat.open_lines, chat.history_lines);
    chat.history = options.history;
    chat.groups = roster.groups;

    chat.peer_count = std::min(roster.names.size(), chat.peers.size());

    for (std::size_t peer = 0; peer < chat.peer_count; ++peer) {
        chat.peers.at(peer) = {.name = std::string(roster.names[peer]), .connected = true};
    }
}

}  // namespace wh::controls
