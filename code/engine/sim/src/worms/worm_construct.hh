// SPDX-License-Identifier: GPL-3.0-or-later
// A worm as the match setup builds it.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <expected>

namespace wh::sim {

// The worm's construction with the simulation part of: worm `slot` of team `team`
// (both 1-based), last among the team object's children, from its roster
// record. It starts where place_worm says (worms/worm_placement.hh), takes
// a handle, drops from there to the ground unless it waits to be placed by
// hand, idles (state IDLE) or waits (state AWAITING_SPAWN), and joins its team's worm
// bag from logic version 93. Its texts' and gauge's objects (the game's
// display part), the clearance search table and the sound channels are not
// simulation state. Where place_worm stops, it stops before the worm
// exists.
[[nodiscard]] std::expected<ObjectId, setup::SetupStop> construct_worm(MatchStage& stage, ObjectId team_object,
                                                                       const SettingsBlock& settings, std::int32_t team,
                                                                       std::int32_t slot);

}  // namespace wh::sim
