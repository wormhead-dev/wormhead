// SPDX-License-Identifier: GPL-3.0-or-later
// The chat line as a match starts: how many lines it and the history show, the
// fewest they may, whether the history starts shown, and the F-keys' targets;
// from the front end's chat options and the settings' participants.
#pragma once

#include <wh/controls/engine/chat_line.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace wh::controls {

// The player's chat options: the registry's Options\ChatLines, PinnedChatLines
// and ChatPinned.
struct ChatOptions {
    std::int32_t open_lines = 0;      // 0: the screen's own
    std::int32_t history_lines = -1;  // -1: 7
    bool history = false;

    friend constexpr bool operator==(const ChatOptions&, const ChatOptions&) = default;
};

// Whom the chat is between: the settings' participants' names (the internal
// charset) and this machine's; whether the F-keys go to them (a network match
// or a played recording); the allied teams' markers (the colour + 16 of each
// team allied to this player that another player owns) and this player's
// alliance mask (a bit by colour: the groups it may read).
struct ChatRoster {
    std::span<const std::string_view> names{};
    std::int32_t local = 0;
    bool ordered = false;
    std::span<const std::int32_t> markers{};
    std::uint32_t groups = 0;
};

// The F-keys' targets (12 entries) and on from them the participants' orders
// (12): two arrays, filled with -1, with the alliances' markers written from F9
// on. The players' sidebar reads them from F9 to a negative entry.
inline constexpr std::size_t CHAT_ORDER_SLOTS = 24;
[[nodiscard]] std::array<std::int32_t, CHAT_ORDER_SLOTS> chat_orders(const ChatRoster& roster);

// The open lines for an option of 0, 10 from 600 rows, else 7; a column of the
// players' sidebar has one slot more.
[[nodiscard]] std::int32_t screen_chat_lines(std::int32_t screen_height);

// What the match's setup writes for the chat:
// - the F-keys from F1: each participant but this one in order (when
//   ordered), then from F9 the markers, which past F12 run on into the
//   participants' orders as WA.exe writes them;
// - the fewest lines: the participants and the run of entries from F9 on
//   through the orders, less one, at least 1;
// - the open lines: the option within [fewest, 32], or the screen's default
//   for 0 (10 from 600 rows, else 7); the history's within the same, or 7
//   for -1; the open lines at least the history's;
// - the history shown as the option says; the peers named as the roster,
//   at most 13; the groups this player may read.
void set_up_chat(ChatLine& chat, const ChatOptions& options, const ChatRoster& roster, std::int32_t screen_height);

}  // namespace wh::controls
