// SPDX-License-Identifier: GPL-3.0-or-later
// The zone's part of the turn's end (wh/sim/state/zone.hh), where the manager
// plays it out (before_next_turn).
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <optional>

namespace wh::sim {

// The turn's end played out (with the community rules' end): a
// turn played is counted, and the zone's step and the water's rise fall due
// by the rule. The match's start, and the placement turns before it, are no
// turns played (`turn`'s match start still pending). Once a turn;
// nothing without the zone.
void end_zone_turn(MatchState& match, const ManagerTurnBlock& turn);

// Whether the zone is to close a step before the next turn.
[[nodiscard]] bool zone_close_due(const MatchState& match);

// The zone closes a step: the collision mask outside it is cleared, the
// whole height of the landscape's clip, and a frontend hears ZoneCut to cut
// the art.
void close_zone(MatchDelivery& delivery);

// The pixels the water is to rise for the zone before the next turn; none
// when no rise is due.
[[nodiscard]] std::optional<std::int32_t> zone_water_due(const MatchState& match);

// Whether an active zone's rule raises water. When it does, the zone alone
// controls the match's water and sudden death's own rise does not happen,
// before the zone's first rise or after it.
[[nodiscard]] bool zone_water_rises(const MatchState& match);

// The zone's rise has started.
void zone_water_started(MatchState& match);

}  // namespace wh::sim
