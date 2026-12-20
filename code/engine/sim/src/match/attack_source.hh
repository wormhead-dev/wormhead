// SPDX-License-Identifier: GPL-3.0-or-later
// Who an attack belongs to, for the hidden and realtime turns' statistics:
// while an attack's message is handled, the manager records damage for the
// attacking team and worm, not just the turn's holder.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

struct AttackSource {
    std::int32_t team = 0;
    std::int32_t worm = 0;

    friend bool operator==(const AttackSource&, const AttackSource&) = default;
};

// The team and worm an attacking object belongs to; either is 0 when it is
// not known from the object itself.
[[nodiscard]] AttackSource attack_source_of(const MatchState& match, ObjectId sender);

// Sets the match's current attack source for the synchronous delivery of an
// attack's message, and restores the previous one when it ends.
class AttackScope {
public:
    AttackScope(MatchState& match, ObjectId sender);
    ~AttackScope();

    AttackScope(const AttackScope&) = delete;
    AttackScope& operator=(const AttackScope&) = delete;

private:
    MatchState* match_ = nullptr;
    std::int32_t previous_team_ = 0;
    std::int32_t previous_worm_ = 0;
};

}  // namespace wh::sim
