// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape entity as the match setup builds it.
#pragma once

#include <wh/sim/state/match_state.hh>

namespace wh::sim {

// It with the landscape object's construction: the landscape, an entity of the
// landscape's layer and shape 1, last among the manager's children, at
// (0, 0), with the map's size. Its sky bands and debris are drawing.
ObjectId construct_landscape_entity(MatchState& match, ObjectId manager);

}  // namespace wh::sim
