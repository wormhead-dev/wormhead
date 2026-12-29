// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/sequential_turn_policy.hh>

#include <cstdint>

namespace wh::sim {

std::uint32_t SequentialTurnPolicy::state_checksum(const MatchState& /*match*/) const { return 0; }

const TeamTurnPolicy& SequentialTurnPolicy::teams() const { return teams_; }

const ShotPolicy& SequentialTurnPolicy::shots() const { return shots_; }

const TurnFlowPolicy& SequentialTurnPolicy::flow() const { return flow_; }

}  // namespace wh::sim
