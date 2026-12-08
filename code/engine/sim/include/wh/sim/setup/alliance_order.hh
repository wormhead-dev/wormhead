// SPDX-License-Identifier: GPL-3.0-or-later
// The alliances' turn order: drawn from the seed or read from the request,
// then the match seed's roll.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>

namespace wh::sim::setup {

// The lead alliance (SettingsBlock::first_alliance) the seed modulo the
// alliance count, then each alliance's opening team the next roll modulo its
// teams, each pick rolling the seed (srand(seed); (rand << 16) + rand).
void draw_alliances(PreMatch& match);

// The recorded order: none drawn (mode 0), drawn and then read over
// (0xFFFF), or read: the lead, each alliance's opening team and, with
// stockpiling, its stocked weapons, and from header format 12 for logic -1
// to 1 the worm select over the expansion's.
void apply_alliance_order(const MatchRequest& request, PreMatch& match);

// The match seed (SettingsBlock::match_seed) is the rolling seed, which rolls
// once.
void roll_match_seed(PreMatch& match);

}  // namespace wh::sim::setup
