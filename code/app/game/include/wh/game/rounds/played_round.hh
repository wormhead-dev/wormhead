// SPDX-License-Identifier: GPL-3.0-or-later
// A round of a match, offline or online, that the match goes on from.
#pragma once

#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

namespace wh::game {

// A round played: its request with the round counted
// (sim::setup::count_round), its pre-match as the land left it, and its
// results.
struct PlayedRound {
    sim::setup::MatchRequest counted;
    sim::setup::PreMatch launched;
    sim::RoundResults results;
};

}  // namespace wh::game
