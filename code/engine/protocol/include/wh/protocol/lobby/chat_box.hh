// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- the chat box of WA.exe 3.8.1's host screen: what it
// sends to every player for a line typed in it and ended with Enter, as a chat
// message's "TYPE:FROM:TO:TEXT" (opcode 0).
//
//   text              GLB:nick:ALL:text
//   /me text          SYS:nick:ALL:nick text
//   /msg to text      PRV:nick:to:text, `to` cut to 16 bytes
//
// A command is what follows the '/' up to the first space, in any case;
// what follows that space is the rest. The box takes at most 500 bytes,
// without what the line adds, and empties itself on any line but an empty
// one, whether it sends it or not. A player's box, in a game joined, sends
// the same, and takes /afk and /away besides (away_command).
#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace wh::protocol::lobby {

// The most bytes the box takes.
inline constexpr std::size_t CHAT_BOX_LENGTH = 500;
// The most bytes of the nick a private line names (/msg).
inline constexpr std::size_t CHAT_TARGET_LENGTH = 16;

// The line the box sends for `typed`, in the players' code page, from the
// host's `nick`. None for an empty line, for /me or /msg without text, for
// /msg with no space after the nick, and for any other command, which the
// box answers on the host's screen alone. Nothing is trimmed: a line of
// spaces is sent.
[[nodiscard]] std::optional<std::string> chat_box_line(std::string_view typed, std::string_view nick);

// Whether `typed` is /afk or /away, which a player's box takes for itself: in
// any case, and whatever follows the command.
[[nodiscard]] bool away_command(std::string_view typed);

}  // namespace wh::protocol::lobby
