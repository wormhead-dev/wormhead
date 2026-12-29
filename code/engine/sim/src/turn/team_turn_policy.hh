// SPDX-License-Identifier: GPL-3.0-or-later
// The part of the turn policy that holds a team's turn state: its clock, its
// retreat, its worm choice and what the team may do. In WA's sequential turns
// the turn has one of each; in WORMHEAD's simultaneous turns each team of the
// window has its own.
#pragma once

#include <match/handlers.hh>

#include <cstdint>

namespace wh::sim {

class TeamTurnPolicy {
public:
    TeamTurnPolicy() = default;
    TeamTurnPolicy(const TeamTurnPolicy&) = delete;
    TeamTurnPolicy& operator=(const TeamTurnPolicy&) = delete;
    TeamTurnPolicy(TeamTurnPolicy&&) = delete;
    TeamTurnPolicy& operator=(TeamTurnPolicy&&) = delete;
    virtual ~TeamTurnPolicy() = default;

    // The turn's clock.
    [[nodiscard]] virtual bool timer_runs(MatchState& match, const ManagerTurnBlock& turn) const = 0;
    // One frame off the turn's time.
    virtual void count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const = 0;
    // `team`'s hot seat delay begins or is over.
    virtual void hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team, bool held) const = 0;
    // `team`'s turn time and the doublings it has had.
    [[nodiscard]] virtual std::int32_t& turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn,
                                                          std::uint32_t team) const = 0;
    [[nodiscard]] virtual std::uint32_t& turn_time_doublings(MatchState& match, ManagerTurnBlock& turn,
                                                             std::uint32_t team) const = 0;
    // The team a message from a team or from its worm counts for: the turn's
    // shown team or, when every team keeps its own clock, the sender's.
    [[nodiscard]] virtual std::uint32_t message_team(const MatchState& match, const ManagerTurnBlock& turn,
                                                     const Message& message) const = 0;

    // The retreat.
    [[nodiscard]] virtual std::uint32_t& retreat_time_ms(MatchState& match, ManagerTurnBlock& turn,
                                                         std::uint32_t team) const = 0;
    // Whether a retreat is due but its time has yet to start: the weapon is
    // put away or the turn's time is up, and the worm is still finishing what
    // it does. False again once the retreat's time counts down. A sequential
    // turn has one such mark, whichever `team` is asked for. In a simultaneous
    // turn each team that still plays has its own, and any other has none.
    [[nodiscard]] virtual bool retreat_runs(const MatchState& match, const ManagerTurnBlock& turn,
                                            std::uint32_t team) const = 0;

    // The worm choice and the actions a team may take.
    [[nodiscard]] virtual bool may_choose_worm(const MatchState& match, std::uint32_t team) const = 0;
    virtual void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const = 0;
    virtual void clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const = 0;
    [[nodiscard]] virtual bool blocks_action(MatchState& match, std::uint32_t team, MessageId id) const = 0;
    [[nodiscard]] virtual bool blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                    std::uint32_t team) const = 0;
};

}  // namespace wh::sim
