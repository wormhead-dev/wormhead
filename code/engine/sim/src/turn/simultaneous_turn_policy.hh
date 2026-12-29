// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn policy: every team in play shares a window,
// with its per-team turn state beside WA's stream. Its three parts are the
// simultaneous ones, and the side state is its part of the match's checksum.
#pragma once

#include <turn/simultaneous_shot_policy.hh>
#include <turn/simultaneous_team_turn_policy.hh>
#include <turn/simultaneous_turn_flow_policy.hh>
#include <turn/turn_policy.hh>

#include <cstdint>

namespace wh::sim {

class SimultaneousTurnPolicy final : public TurnPolicy {
public:
    std::uint32_t state_checksum(const MatchState& match) const override;
    const TeamTurnPolicy& teams() const override;
    const ShotPolicy& shots() const override;
    const TurnFlowPolicy& flow() const override;

private:
    SimultaneousTeamTurnPolicy teams_;
    SimultaneousShotPolicy shots_;
    SimultaneousTurnFlowPolicy flow_;
};

}  // namespace wh::sim
