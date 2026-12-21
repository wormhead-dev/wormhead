// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>

#include <cstdint>
#include <string_view>

namespace wh::wormnet {

// The round's choices from the lobby a player joined by `nick`, in the wire's
// code page, once the host started it: the player table and the teams as the
// host sent them, this machine's row, the lobby's scheme, the host's map, and
// the start's seed and logic version, and the game's WORMHEAD rules block;
// `from_wormnet` when the game was joined from WormNET's list.
[[nodiscard]] match_setup::OnlineChoices joined_choices(const protocol::lobby::Client& client, std::string_view nick,
                                                        bool from_wormnet);

// The round's choices on the host, once it started with `seed`: its player
// table and teams, row 0 and its nick, in the wire's code page, its scheme and
// map, the match's logic version (the host sets the round up as a joined
// machine does) and its WORMHEAD rules block; `from_wormnet` for a game listed
// on WormNET.
[[nodiscard]] match_setup::OnlineChoices hosted_choices(const protocol::lobby::Host& host, std::string_view nick,
                                                        std::uint32_t seed, bool from_wormnet);

}  // namespace wh::wormnet
