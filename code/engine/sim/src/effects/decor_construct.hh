// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape decor as the match setup builds it.
#pragma once

#include <wh/sim/state/match_state.hh>

namespace wh::sim {

// The decor's listener, last among the manager's children, and the decor
// under it (scatter_decor, effects/decor_scatter.hh).
void construct_decor(MatchState& match, ObjectId manager);

}  // namespace wh::sim
