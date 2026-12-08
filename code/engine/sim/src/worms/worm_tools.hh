// SPDX-License-Identifier: GPL-3.0-or-later
// The in-place weapons whose shot acts on the turn or the team: Skip Go and
// Surrender (types 14 and 13) tell the manager the team ends its turn
// (message END_TURN) or gives up the match (message SURRENDER); a utility (type 19: Low
// Gravity, Fast Walk, Laser Sight, Invisibility and the rest) sets its bit
// in the team's flags.
#pragma once

#include <match/handlers.hh>

namespace wh::sim {

// Under worm control rules below 2, or from 5 while the worm hangs on the
// parachute (or, below 8, flies the jet pack), the worm stands first; the
// manager hears message END_TURN, and the worm's record counts seven seconds more
// of its turns.
void skip_go(Worm& worm, MatchDelivery& delivery);

// The manager hears message SURRENDER.
void surrender(const Worm& worm, MatchDelivery& delivery);

// The utility's bit (its parameter) in the team's flags is set; from
// logic version 29 a bit already set is cleared.
void use_utility(const Worm& worm, const WeaponDef& weapon, MatchState& match);

}  // namespace wh::sim
