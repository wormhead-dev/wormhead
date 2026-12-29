// SPDX-License-Identifier: GPL-3.0-or-later
// The choice of the turn policy from the match's active rules.
#include <turn/turn_policy.hh>

#include <turn/sequential_turn_policy.hh>
#include <turn/simultaneous_turn_policy.hh>

#include <wh/sim/state/simultaneous_turns.hh>

namespace wh::sim {

TurnPolicy::~TurnPolicy() = default;

const TurnPolicy& sequential_policy() {
    static const SequentialTurnPolicy POLICY;
    return POLICY;
}

const TurnPolicy& simultaneous_policy() {
    static const SimultaneousTurnPolicy POLICY;
    return POLICY;
}

const TurnPolicy& turn_policy(const MatchState& match) {
    return simultaneous_active(match) ? simultaneous_policy() : sequential_policy();
}

}  // namespace wh::sim
