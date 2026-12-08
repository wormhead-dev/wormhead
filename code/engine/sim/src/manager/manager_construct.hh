// SPDX-License-Identifier: GPL-3.0-or-later
// The game manager as the match setup builds it: the manager's construction
// around its children, then the manager's construction.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/settings_block.hh>

namespace wh::sim {

// It up to its children: the manager, the root of the tree, with its frame
// block; the line queue emptied; the world's water level and gravity, and
// its settle thresholds. The camera's ceiling is drawing.
ObjectId construct_manager_base(MatchState& match, const SettingsBlock& settings);

// The speeds below which a hit damps and
// settles an entity, from logic version 486 by the scheme's wind (until 496)
// and the world's gravity.
void init_settle_thresholds(MatchState& match, const SettingsBlock& settings);

// It after its children: the highest team health total, the panel's full
// width.
void measure_team_health(MatchState& match, const Manager& manager);

// The manager's construction after its base: the turn block, with the turn
// scheduler's cursors and whether a worm waits to be placed. Its HUD texts,
// sound slots and music are not simulation state.
void construct_manager(MatchState& match, ObjectId manager, const SettingsBlock& settings);

}  // namespace wh::sim
