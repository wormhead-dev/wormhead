// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/wormnet/lobby/lobby_refusal.hh>

#include <string>
#include <string_view>

namespace wh::app {

// Why a player couldn't join the game the player hosts, as the toast and
// the log tell it: `host_nick` is the nick of the host's row, which a player
// on the same computer often has too, and `in_room` whether the game is in a
// WormNET room, which takes the players who come from its listing.
[[nodiscard]] std::string refusal_text(const wormnet::LobbyRefusal& refused, std::string_view host_nick, bool in_room);

}  // namespace wh::app
