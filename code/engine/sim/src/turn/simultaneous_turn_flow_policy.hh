// SPDX-License-Identifier: GPL-3.0-or-later
// The course of WORMHEAD's simultaneous turns: the shared window's frame
// update, the manager's turn messages for each team and the window's end.
#pragma once

#include <turn/sequential_turn_flow_policy.hh>
#include <turn/turn_flow_policy.hh>

namespace wh::sim {

class SimultaneousTurnFlowPolicy final : public TurnFlowPolicy {
public:
    void start_turn_extension(Manager& manager, MatchDelivery& delivery) const override;
    void end_turn(Manager& manager, MatchDelivery& delivery) const override;
    void advance_turn(Manager& manager, MatchDelivery& delivery) const override;
    bool window_settled(const MatchState& match) const override;
    void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t team) const override;
    void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const override;
    void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    void crate_shower_started(MatchState& match, std::uint32_t team) const override;
    bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) const override;

private:
    // WA's turn, which runs whenever no window is open.
    SequentialTurnFlowPolicy sequential_;
};

}  // namespace wh::sim
