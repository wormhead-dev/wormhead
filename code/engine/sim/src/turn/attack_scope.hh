// SPDX-License-Identifier: GPL-3.0-or-later
// The attack source scope: shared manager and kamikaze code resolves an
// attack message's damage against its shot. The active turn policy selects
// and restores the source around the attack.
#pragma once

#include <turn/turn_policy.hh>

#include <cstdint>

namespace wh::sim {

class AttackScope {
public:
    AttackScope(MatchState& match, std::int32_t team);
    ~AttackScope();

    AttackScope(const AttackScope&) = delete;
    AttackScope& operator=(const AttackScope&) = delete;

private:
    MatchState& match_;
    const TurnPolicy* policy_ = nullptr;
    TurnPolicy::AttackScopeState state_{};
};

}  // namespace wh::sim
