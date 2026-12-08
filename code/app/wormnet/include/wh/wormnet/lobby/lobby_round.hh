// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/match_setup/online_request.hh>
#include <wh/protocol/session/session.hh>

#include <vector>

namespace wh::wormnet {

// A round the host started, as a lobby hands it to the match: what it starts
// from, as WA.exe's lobby leaves its tables, and the links its session plays
// on, the lobby's own connections.
struct LobbyRound {
    match_setup::OnlineChoices choices;
    // The session's links (protocol::session::Setup): a joined player's one,
    // its connection to the host; the host's one a player, in the order of
    // their rows. The lobby carries their bytes, and keeps them until the
    // round is played: the session over them goes before round_played(),
    // before the host's close(), and before the lobby itself.
    std::vector<protocol::session::Link*> links;
    // A later round of the match, started from the end screen.
    bool next_round = false;
    // The match's rounds played before this one (PlayedRounds::count), which
    // its recording counts in its name: every round played before it ended, as
    // the next one starts only after a round that did.
    std::int32_t rounds_before = 0;
};

}  // namespace wh::wormnet
