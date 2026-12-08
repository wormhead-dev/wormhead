// SPDX-License-Identifier: GPL-3.0-or-later
// Message OLD_RULE_ON, which the manager reads only before logic
// version -1: word 0 turns one of the match's old rules on.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The old rule message OLD_RULE_ON turns on, by what it sets: the weapon drop's
// excluded kind moves, the worm particles take their second event, or
// spending score is blocked.
enum class OldRule : std::int32_t {
    DROP_EXCLUSION_SHIFTED = 1,
    PARTICLE_VARIANT = 3,
    SCORE_SPENDING_BLOCKED = 4,
};

struct OldRuleOn {
    static constexpr MessageId ID = MessageId::OLD_RULE_ON;
    OldRule rule{};  // [0] any other value turns nothing on
    friend bool operator==(const OldRuleOn&, const OldRuleOn&) = default;
};

static_assert(sizeof(OldRuleOn) == 4 && offsetof(OldRuleOn, rule) == 0);
static_assert(WordLayout<OldRuleOn> && MessageType<OldRuleOn>);

}  // namespace wh::sim
