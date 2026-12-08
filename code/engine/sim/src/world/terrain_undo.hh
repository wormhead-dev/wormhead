// SPDX-License-Identifier: GPL-3.0-or-later
// The count of what the instant replay's undo saves of each landscape edit
// (TerrainUndo). The edits call it with the rectangle they change before
// they change it.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// It on the rectangle from (left, top) up to but not including (right,
// bottom): while the undo is armed and not full, the rectangle clamped to the
// map (left and top to 0, right and bottom to MatchSetup's map_width and
// map_height) is counted when it is not empty: 24 bytes, then its art's
// bytes, then twice its mask bytes, each part checked against the capacity as
// it is added.
void save_terrain_undo(MatchState& match, std::int32_t left, std::int32_t top, std::int32_t right, std::int32_t bottom);

}  // namespace wh::sim
