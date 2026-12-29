// SPDX-License-Identifier: GPL-3.0-or-later
// The turn-mode policy: WA's sequential turns and WORMHEAD's simultaneous
// turns as one interface, chosen from the match's active rules. It is in
// three parts, each an interface of its own: a team's turn state, the shots'
// books and the turn's course. Shared manager, weapon and worm code names the
// part and the operation it needs, and the sequential and simultaneous
// implementations hold the mode's behavior.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

class ShotPolicy;
class TeamTurnPolicy;
class TurnFlowPolicy;

class TurnPolicy {
public:
    TurnPolicy() = default;
    TurnPolicy(const TurnPolicy&) = delete;
    TurnPolicy& operator=(const TurnPolicy&) = delete;
    TurnPolicy(TurnPolicy&&) = delete;
    TurnPolicy& operator=(TurnPolicy&&) = delete;
    virtual ~TurnPolicy();

    // The side state's part of the match checksum (0 when there is none).
    [[nodiscard]] virtual std::uint32_t state_checksum(const MatchState& match) const = 0;

    // A team's clock, retreat, worm choice and what it may do.
    [[nodiscard]] virtual const TeamTurnPolicy& teams() const = 0;
    // Shot availability and ammo, damage attribution and shot statistics.
    [[nodiscard]] virtual const ShotPolicy& shots() const = 0;
    // The turn's start, frame and end, and the manager's messages.
    [[nodiscard]] virtual const TurnFlowPolicy& flow() const = 0;
};

// The policy `match`'s active rules select: simultaneous under WORMHEAD's
// active-rules SIMULTANEOUS turn mode (for either SETTLE or IMMEDIATE turn
// end), otherwise sequential.
[[nodiscard]] const TurnPolicy& turn_policy(const MatchState& match);

[[nodiscard]] const TurnPolicy& sequential_policy();
[[nodiscard]] const TurnPolicy& simultaneous_policy();

// One worm's queued reaction line, shared by both policies' turn speech.
[[nodiscard]] bool say_queued_reaction_worm(MatchDelivery& delivery, std::uint32_t team, std::uint32_t worm);

}  // namespace wh::sim
