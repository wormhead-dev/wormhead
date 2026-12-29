// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the turn policy that runs the turn's course: its start, its
// frame and its end, and the manager's messages that move it on (a weapon
// used or put away, the end of a turn, a surrender, the next worm).
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

class TurnFlowPolicy {
public:
    TurnFlowPolicy() = default;
    TurnFlowPolicy(const TurnFlowPolicy&) = delete;
    TurnFlowPolicy& operator=(const TurnFlowPolicy&) = delete;
    TurnFlowPolicy(TurnFlowPolicy&&) = delete;
    TurnFlowPolicy& operator=(TurnFlowPolicy&&) = delete;
    virtual ~TurnFlowPolicy() = default;

    // The turn's lifecycle and frame.
    virtual void start_turn_extension(Manager& manager, MatchDelivery& delivery) const = 0;
    virtual void end_turn(Manager& manager, MatchDelivery& delivery) const = 0;
    virtual void advance_turn(Manager& manager, MatchDelivery& delivery) const = 0;
    [[nodiscard]] virtual bool window_settled(const MatchState& match) const = 0;

    // The manager's messages.
    virtual void weapon_used(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    virtual void weapon_done(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    virtual void end_turn_message(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    [[nodiscard]] virtual bool surrender_has_turn(const MatchState& match, const ManagerTurnBlock& turn,
                                                  std::int32_t team) const = 0;
    virtual void finish_surrender(Manager& manager, MatchDelivery& delivery, std::int32_t team) const = 0;
    virtual void next_worm(Manager& manager, const Message& message, MatchDelivery& delivery) const = 0;
    virtual void crate_shower_started(MatchState& match, std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool say_queued_reaction(Manager& manager, MatchDelivery& delivery) const = 0;
};

}  // namespace wh::sim
