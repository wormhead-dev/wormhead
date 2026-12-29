// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/sequential_shot_policy.hh>

#include <wh/sim/state/manager.hh>

#include <cstdint>

namespace wh::sim {

bool SequentialShotPolicy::shot_available(const MatchState& /*match*/, std::uint32_t /*team*/, ids::Weapon /*weapon*/,
                                          bool /*repeat_shot*/) const {
    return true;
}

bool SequentialShotPolicy::take_reserved_ammo(MatchState& /*match*/, std::uint32_t /*team*/) const { return false; }

bool SequentialShotPolicy::rope_rethrow_starts_new_shot(const MatchState& /*match*/) const { return true; }

void SequentialShotPolicy::resolve_damage_source(const MatchState& /*match*/, const ManagerTurnBlock& /*turn*/,
                                                 std::int32_t& /*shooter_team*/, std::int32_t& /*shooter_worm*/,
                                                 bool& environmental) const {
    environmental = false;
}

void SequentialShotPolicy::record_shot_damage(MatchState& /*match*/, const ManagerTurnBlock& /*turn*/,
                                              std::uint32_t /*shooter_team*/, std::uint32_t /*shooter_worm*/,
                                              std::uint32_t /*damage*/, bool /*kill*/, bool /*environmental*/) const {}

void SequentialShotPolicy::finish_shot_stats(MatchState& /*match*/) const {}

bool SequentialShotPolicy::self_kill_shot_ended(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                                std::uint32_t /*team*/) const {
    return turn.shot_ended_turn != 0;
}

void SequentialShotPolicy::clear_damage_source(MatchState& /*match*/) const {}

bool SequentialShotPolicy::opens_strike_scope(const MatchState& /*match*/) const { return false; }

std::uint32_t SequentialShotPolicy::mine_shot_worm(const MatchState& /*match*/, const MineBlock& /*mine*/) const {
    return 0;
}

void SequentialShotPolicy::begin_attack_binding(MatchState& /*match*/, ShotPolicy::AttackBindingState& state,
                                                std::uint32_t /*worm*/, bool /*environmental*/,
                                                std::int32_t /*source_team*/, bool /*preserve*/) const {
    state = {};
}

void SequentialShotPolicy::end_attack_binding(MatchState& /*match*/,
                                              const ShotPolicy::AttackBindingState& /*state*/) const {}

void SequentialShotPolicy::begin_attack_scope(MatchState& /*match*/, ShotPolicy::AttackScopeState& state,
                                              std::int32_t /*team*/) const {
    state = {};
}

void SequentialShotPolicy::end_attack_scope(MatchState& /*match*/, ShotPolicy::AttackScopeState& /*state*/) const {}

}  // namespace wh::sim
