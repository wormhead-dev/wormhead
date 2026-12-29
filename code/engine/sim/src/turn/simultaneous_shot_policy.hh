// SPDX-License-Identifier: GPL-3.0-or-later
// Shot bookkeeping in WORMHEAD's simultaneous turns: each team's shots, the
// ammunition they hold and whose shot a hit counts for.
#pragma once

#include <turn/shot_policy.hh>

namespace wh::sim {

class SimultaneousShotPolicy final : public ShotPolicy {
public:
    bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                        bool repeat_shot) const override;
    bool take_reserved_ammo(MatchState& match, std::uint32_t team) const override;
    bool rope_rethrow_starts_new_shot(const MatchState& match) const override;
    void resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t& shooter_team,
                               std::int32_t& shooter_worm, bool& environmental) const override;
    void record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                            std::uint32_t shooter_worm, std::uint32_t damage, bool kill,
                            bool environmental) const override;
    void finish_shot_stats(MatchState& match) const override;
    bool self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
    void clear_damage_source(MatchState& match) const override;
    bool opens_strike_scope(const MatchState& match) const override;
    std::uint32_t mine_shot_worm(const MatchState& match, const MineBlock& mine) const override;
    void begin_attack_binding(MatchState& match, ShotPolicy::AttackBindingState& state, std::uint32_t worm,
                              bool environmental, std::int32_t source_team, bool preserve) const override;
    void end_attack_binding(MatchState& match, const ShotPolicy::AttackBindingState& state) const override;
    void begin_attack_scope(MatchState& match, ShotPolicy::AttackScopeState& state, std::int32_t team) const override;
    void end_attack_scope(MatchState& match, ShotPolicy::AttackScopeState& state) const override;
};

}  // namespace wh::sim
