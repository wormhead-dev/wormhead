// SPDX-License-Identifier: GPL-3.0-or-later
// What a weapon group's key chooses, for a front end to show before it is
// pressed: a front end's own weapon panel names the weapon the lit cell's
// key goes on to ("F1 again: Homing Missile").
#pragma once

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::controls {

// The weapon group `group`'s key (Action::WEAPON_GROUP_0 + group) for `team`
// holding `held`, as the game chooses: the group's next kind the team can use
// now after the one held, or its first; NONE when the team can use none of the
// group.
[[nodiscard]] sim::Weapon group_key_pick(const sim::MatchState& match, std::int32_t team, std::int32_t group,
                                         sim::Weapon held);

}  // namespace wh::controls
