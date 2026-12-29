// SPDX-License-Identifier: GPL-3.0-or-later
// One worm's queued reaction line, which both turn modes say at the turn's
// end.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

// Says the line `worm` of `team` has queued and clears the queue. False when
// the worm has none.
[[nodiscard]] bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm);

}  // namespace wh::sim
