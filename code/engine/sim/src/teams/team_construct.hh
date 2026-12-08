// SPDX-License-Identifier: GPL-3.0-or-later
// The teams as the match setup builds them.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/setup/setup_stop.hh>
#include <wh/sim/state/settings_block.hh>

#include <cstdint>
#include <expected>

namespace wh::sim {

// It with the team object's constructor and its worms
// (worms/worm_construct.hh): a team per roster record, in roster order, last
// among the manager's children, each with its worms. Stops where a worm
// does.
[[nodiscard]] std::expected<void, setup::SetupStop> construct_teams(MatchStage& stage, ObjectId manager,
                                                                    const SettingsBlock& settings);

// A worm joins the team's worm bag while it has room for it (at most
// 100).
void append_to_worm_bag(TeamBlock& team, std::int32_t slot);

}  // namespace wh::sim
