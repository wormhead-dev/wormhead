// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/simultaneous_turn_policy.hh>

#include <wh/sim/state/simultaneous_turns.hh>

#include <cstdint>

namespace wh::sim {

std::uint32_t SimultaneousTurnPolicy::state_checksum(const MatchState& match) const {
    return simultaneous_checksum(match);
}

const TeamTurnPolicy& SimultaneousTurnPolicy::teams() const { return teams_; }

const ShotPolicy& SimultaneousTurnPolicy::shots() const { return shots_; }

const TurnFlowPolicy& SimultaneousTurnPolicy::flow() const { return flow_; }

}  // namespace wh::sim
