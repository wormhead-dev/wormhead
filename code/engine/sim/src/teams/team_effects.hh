// SPDX-License-Identifier: GPL-3.0-or-later
// Low Gravity and Damage x2. In the original game one team has its turn and
// they hold for the whole match until it is over. In an online match that waits
// between its rounds (wh/sim/state/round_gate.hh) the teams have their turns
// together, but each player recorded theirs alone, without the others' effects.
// So there they are the team's own, from the use to the start of the next
// round:
//  - gravity is halved for the team's worms and for what the team has fired or
//    laid, wherever it flies; a crate, or anything else that is nobody's, falls
//    as ever;
//  - damage is doubled for whatever the team's weapons hurt.
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// The bits the two set in the team's flags (TeamRecord::flags).
inline constexpr std::uint32_t LOW_GRAVITY_FLAG = 1U << 0;
inline constexpr std::uint32_t DOUBLE_DAMAGE_FLAG = 1U << 4;

// The gravity the object being handled feels.
[[nodiscard]] std::int32_t felt_gravity(const MatchState& match);

// What the damage and the reach of a hit by `team` (0 for nobody's) are
// multiplied by: 1 or 2.
[[nodiscard]] std::int32_t damage_multiplier(const MatchState& match, std::int32_t team);

}  // namespace wh::sim
