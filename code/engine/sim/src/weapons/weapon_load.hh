// SPDX-License-Identifier: GPL-3.0-or-later
// What the weapons' objects in flight may weigh: a launcher fires only
// while the load, its own shot added, stays at or under 700.
#pragma once

#include <wh/math/wrapping.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

inline constexpr std::int32_t HEAVIEST_WEAPON_LOAD = 700;
// What a projectile and an arrow in the match weigh.
inline constexpr std::int32_t PROJECTILE_WEIGHT = 7;
inline constexpr std::int32_t ARROW_WEIGHT = 2;

// Whether a shot that weighs `weight` would take the load past its limit.
[[nodiscard]] inline bool overloads(const MatchState& match, std::int32_t weight) {
    return math::wrapping_add(match.transient.weapon_load, weight) > HEAVIEST_WEAPON_LOAD;
}

}  // namespace wh::sim
