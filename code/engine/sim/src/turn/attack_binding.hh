// SPDX-License-Identifier: GPL-3.0-or-later
// The attack source binding scope: shared weapon code marks the shooter or
// environmental blast an outgoing attack belongs to. The active turn policy
// records it for damage attribution; run it round the attack.
#pragma once

#include <turn/turn_policy.hh>

#include <cstdint>

namespace wh::sim {

class AttackBinding {
public:
    AttackBinding(MatchState& match, std::uint32_t worm, bool environmental = false, std::int32_t source_team = 0,
                  bool preserve = false);
    ~AttackBinding();

    AttackBinding(const AttackBinding&) = delete;
    AttackBinding& operator=(const AttackBinding&) = delete;

private:
    MatchState& match_;
    const TurnPolicy* policy_ = nullptr;
    TurnPolicy::AttackBindingState state_{};
};

}  // namespace wh::sim
