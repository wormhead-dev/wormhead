// SPDX-License-Identifier: GPL-3.0-or-later
// A team's turn state in WA's sequential turns: the turn's one clock, retreat
// and worm choice are the team's whose turn it is.
#pragma once

#include <turn/team_turn_policy.hh>

namespace wh::sim {

class SequentialTeamTurnPolicy final : public TeamTurnPolicy {
public:
    bool timer_runs(MatchState& match, const ManagerTurnBlock& turn) const override;
    void count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const override;
    void hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team, bool held) const override;
    std::int32_t& turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    std::uint32_t& turn_time_doublings(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    std::uint32_t message_team(const MatchState& match, const ManagerTurnBlock& turn,
                               const Message& message) const override;
    std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    bool retreat_runs(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
    bool may_choose_worm(const MatchState& match, std::uint32_t team) const override;
    void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const override;
    void clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const override;
    bool blocks_action(MatchState& match, std::uint32_t team, MessageId id) const override;
    bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
};

}  // namespace wh::sim
