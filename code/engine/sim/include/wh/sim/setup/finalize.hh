// SPDX-License-Identifier: GPL-3.0-or-later
// The match data at the second capture point of the setup (S3): what
// the setup's last pass builds before the object tree.
#pragma once

#include <wh/sim/setup/built_match.hh>

namespace wh::sim::setup {

// The setup's last pass up to its call of the manager's construction,
// the simulation's part, on a match as init_match_world leaves it (S2): the
// handle registry, a fresh world, the map's border and bounds, the weapon
// table (setup/weapon_table.hh), the roster, the clocks and the water, the
// shuffle bags (the crate chances cut in match.settings), the generators and
// the participant rules, the weapon bag and the standings. The result is the
// match at S3. A settings block with more than ten alliances, which the
// weapon table would write past, is noted in match.state.unported and leaves
// the table as it was. Left out because nothing in wh-sim reads them: the
// engine's queues, buffers, HUD and team-order tables, the display's size,
// the cameras and the match's data fields the simulation does not model (the
// team clocks, the frame-time scale, the screen's modes, the per-player
// team counts, the alliance flags), the crate and mine registries, and the
// effects' generator (seeded like the placement generator).
void finalize_match_data(BuiltMatch& match);

}  // namespace wh::sim::setup
