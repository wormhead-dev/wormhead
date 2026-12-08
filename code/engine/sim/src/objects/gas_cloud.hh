// SPDX-License-Identifier: GPL-3.0-or-later
// Gas clouds (the scatter effect, class tag 25): given off by walking shots,
// they drift, rise and swell, poisoning the worms near them every eleventh
// frame until they fade.
#pragma once

#include <match/handlers.hh>

#include <wh/math/fixed.hh>

#include <cstdint>

namespace wh::sim {

// A cloud under `owner` at (x, y) of poison
// `strength` for `team`; how fast it fades takes a draw from the match's
// generator.
ObjectId construct_gas_cloud(MatchState& match, ObjectId owner, math::Fixed x, math::Fixed y, std::int32_t strength,
                             std::int32_t team);

}  // namespace wh::sim
