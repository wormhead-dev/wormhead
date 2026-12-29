// SPDX-License-Identifier: GPL-3.0-or-later
// WA's sequential turn policy: one team's turn at a time. Its three parts are
// the sequential ones, and it adds nothing to the match's checksum.
#pragma once

#include <turn/sequential_shot_policy.hh>
#include <turn/sequential_team_turn_policy.hh>
#include <turn/sequential_turn_flow_policy.hh>
#include <turn/turn_policy.hh>

#include <cstdint>

namespace wh::sim {

class SequentialTurnPolicy final : public TurnPolicy {
public:
    std::uint32_t state_checksum(const MatchState& match) const override;
    const TeamTurnPolicy& teams() const override;
    const ShotPolicy& shots() const override;
    const TurnFlowPolicy& flow() const override;

private:
    SequentialTeamTurnPolicy teams_;
    SequentialShotPolicy shots_;
    SequentialTurnFlowPolicy flow_;
};

}  // namespace wh::sim
