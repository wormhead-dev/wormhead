// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn policy: every team in play shares a window,
// with its per-team turn state beside WA's stream and its own turn update,
// messages, shot accounting and damage attribution.
#pragma once

#include <turn/turn_policy.hh>

namespace wh::sim {

class SimultaneousTurnPolicy final : public TurnPolicy {
public:
    std::uint32_t state_checksum(const MatchState& match) const override;
    bool timer_runs(MatchState& match, const ManagerTurnBlock& turn) const override;
    void count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const override;
    void hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team, bool held) const override;
    std::int32_t& turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    std::uint32_t& turn_time_doublings(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    std::uint32_t message_team(const MatchState& match, const ManagerTurnBlock& turn,
                               const Message& message) const override;
    void start_turn_extension(Manager& manager, MatchDelivery& delivery) const override;
    void end_turn(Manager& manager, MatchDelivery& delivery) const override;
    void advance_turn(Manager& manager, MatchDelivery& delivery) const override;
    bool window_settled(const MatchState& match) const override;
    bool may_choose_worm(const MatchState& match, std::uint32_t team) const override;
    void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const override;
    void clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const override;
    bool blocks_action(MatchState& match, std::uint32_t team, MessageId id) const override;
    bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
    void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t team) const override;
    void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const override;
    void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const override;
    bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                        bool repeat_shot) const override;
    bool take_reserved_ammo(MatchState& match, std::uint32_t team) const override;
    bool rope_rethrow_starts_new_shot(const MatchState& match) const override;
    std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team) const override;
    bool retreat_runs(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
    void crate_shower_started(MatchState& match, std::uint32_t team) const override;
    void resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t& shooter_team,
                               std::int32_t& shooter_worm, bool& environmental) const override;
    void record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                            std::uint32_t shooter_worm, std::uint32_t damage, bool kill,
                            bool environmental) const override;
    void finish_shot_stats(MatchState& match) const override;
    bool self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team) const override;
    bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) const override;
    void clear_damage_source(MatchState& match) const override;
    bool opens_strike_scope(const MatchState& match) const override;
    std::uint32_t mine_shot_worm(const MatchState& match, const MineBlock& mine) const override;
    void begin_attack_binding(MatchState& match, TurnPolicy::AttackBindingState& state, std::uint32_t worm,
                              bool environmental, std::int32_t source_team, bool preserve) const override;
    void end_attack_binding(MatchState& match, const TurnPolicy::AttackBindingState& state) const override;
    void begin_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& state, std::int32_t team) const override;
    void end_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& state) const override;
};

}  // namespace wh::sim
