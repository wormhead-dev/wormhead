// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn policy: every team in play shares a window,
// with its per-team turn state beside WA's stream and its own turn update,
// messages, shot accounting and damage attribution.
#pragma once

#include <turn/turn_policy.hh>

namespace wh::sim {

class SimultaneousTurnPolicy {
public:
    static std::uint32_t state_checksum(const MatchState& match);
    static bool timer_runs(MatchState& match, const ManagerTurnBlock& turn);
    static void start_turn_extension(Manager& manager, MatchDelivery& delivery);
    static void end_turn(Manager& manager, MatchDelivery& delivery);
    static void advance_turn(Manager& manager, MatchDelivery& delivery);
    static bool window_settled(const MatchState& match);
    static bool may_choose_worm(const MatchState& match, std::uint32_t team);
    static void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed);
    static void clear_worm_choice_on_key(MatchState& match, std::uint32_t team);
    static bool blocks_action(MatchState& match, std::uint32_t team, MessageId id);
    static bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team);
    static void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery);
    static void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery);
    static void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery);
    static bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t team);
    static void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team);
    static void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery);
    static bool shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                               bool repeat_shot = false);
    static bool take_reserved_ammo(MatchState& match, std::uint32_t team);
    static bool rope_rethrow_starts_new_shot(const MatchState& match);
    static std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team);
    static void crate_shower_started(MatchState& match, std::uint32_t team);
    static void resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn, std::int32_t& shooter_team,
                                      std::int32_t& shooter_worm, bool& environmental);
    static void record_shot_damage(MatchState& match, const ManagerTurnBlock& turn, std::uint32_t shooter_team,
                                   std::uint32_t shooter_worm, std::uint32_t damage, bool kill, bool environmental);
    static void finish_shot_stats(MatchState& match);
    static bool self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn, std::uint32_t team);
    static bool say_queued_reaction(Manager& manager, MatchDelivery& delivery);
    static void clear_damage_source(MatchState& match);
    static bool opens_strike_scope(const MatchState& match);
    static std::uint32_t mine_shot_worm(const MatchState& match, const MineBlock& mine);
    static void begin_attack_binding(MatchState& match, TurnPolicy::AttackBindingState& state, std::uint32_t worm,
                                     bool environmental, std::int32_t source_team, bool preserve);
    static void end_attack_binding(MatchState& match, const TurnPolicy::AttackBindingState& state);
    static void begin_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& state, std::int32_t team);
    static void end_attack_scope(MatchState& match, TurnPolicy::AttackScopeState& state);
};

}  // namespace wh::sim
