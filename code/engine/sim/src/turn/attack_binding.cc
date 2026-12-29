// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/attack_binding.hh>

#include <turn/turn_policy.hh>

namespace wh::sim {

AttackBinding::AttackBinding(MatchState& match, std::uint32_t worm, bool environmental, std::int32_t source_team,
                             bool preserve)
    : match_(match)
    , policy_(&turn_policy(match).shots()) {
    policy_->begin_attack_binding(match_, state_, worm, environmental, source_team, preserve);
}

AttackBinding::~AttackBinding() { policy_->end_attack_binding(match_, state_); }

}  // namespace wh::sim
