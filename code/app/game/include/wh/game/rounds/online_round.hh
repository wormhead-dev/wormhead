// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/rounds/played_round.hh>
#include <wh/match_setup/online_request.hh>
#include <wh/protocol/lobby/round_over.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::protocol::session {
class Link;
}  // namespace wh::protocol::session

namespace wh::game {

// A round of an online match to play: what the lobby started it from, the
// links its session plays on, which are the lobby's connections (on the
// host, link i serves the round's participant i + 1), and for a later round
// of the match the round it goes on from.
struct OnlineRound {
    match_setup::OnlineChoices choices;
    std::vector<protocol::session::Link*> links;
    std::optional<PlayedRound> before;
    // The match's rounds played before this one, which the round's
    // recording counts in its name.
    std::int32_t rounds_before = 0;
};

// How an online round ended, once its session let the links go.
struct OnlineRoundEnd {
    // What the lobby reports and counts.
    protocol::lobby::RoundOver over;
    // The seed the host's next round starts with: a library map's next pick,
    // else what the round's setup rolled it on to.
    std::uint32_t rolling_seed = 0;
    // The round, counted: the match goes on from it, or its teams'
    // statistics are counted on it once it ended the match. None for a round
    // that didn't end.
    std::optional<PlayedRound> played;
};

}  // namespace wh::game
