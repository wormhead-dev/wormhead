// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/attack_scope.hh>

#include <turn/turn_policy.hh>

namespace wh::sim {

AttackScope::AttackScope(MatchState& match, std::int32_t team) : match_(match), policy_(&turn_policy(match).shots()) {
    policy_->begin_attack_scope(match_, state_, team);
}

AttackScope::~AttackScope() { policy_->end_attack_scope(match_, state_); }

}  // namespace wh::sim
