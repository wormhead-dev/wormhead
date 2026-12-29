// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/sequential_team_turn_policy.hh>

#include <manager/manager_sound.hh>
#include <teams/team_records.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/state/manager.hh>

#include <cstdint>

namespace wh::sim {

bool SequentialTeamTurnPolicy::timer_runs(MatchState& match, const ManagerTurnBlock& turn) const {
    if (turn.worm_turn_ended != 0 || turn.retreat_active != 0 || turn.retreat_time_ms != 0) {
        return false;
    }

    if (turn.team == 0 || turn.timer_frozen != 0) {
        return false;
    }

    return !match.settings.timer_waits_for_worm || worm_record(match, turn.team, turn.worm).turn_running == 0;
}

void SequentialTeamTurnPolicy::count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const {
    if (turn.turn_time_left_ms == 0) {
        return;
    }

    // The turn's frame counts are statistics. The time running out ticks
    // its last tick.
    turn.turn_time_left_ms = math::wrapping_sub(turn.turn_time_left_ms, FRAME_MS);

    if (turn.turn_time_left_ms <= 0) {
        turn.turn_time_left_ms = 0;
        queue_countdown_tick(delivery, 0);
    }
}

void SequentialTeamTurnPolicy::hold_turn_time(MatchState& /*match*/, ManagerTurnBlock& turn, std::uint32_t /*team*/,
                                              bool held) const {
    turn.timer_frozen = held ? 1 : 0;
}

std::int32_t& SequentialTeamTurnPolicy::turn_time_left_ms(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                          std::uint32_t /*team*/) const {
    return turn.turn_time_left_ms;
}

std::uint32_t& SequentialTeamTurnPolicy::turn_time_doublings(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                             std::uint32_t /*team*/) const {
    return turn.turn_time_doublings;
}

std::uint32_t SequentialTeamTurnPolicy::message_team(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                                     const Message& /*message*/) const {
    return turn.last_team;
}

std::uint32_t& SequentialTeamTurnPolicy::retreat_time_ms(MatchState& /*match*/, ManagerTurnBlock& turn,
                                                         std::uint32_t /*team*/) const {
    return turn.retreat_time_ms;
}

bool SequentialTeamTurnPolicy::retreat_runs(const MatchState& /*match*/, const ManagerTurnBlock& turn,
                                            std::uint32_t /*team*/) const {
    return turn.retreat_active != 0;
}

bool SequentialTeamTurnPolicy::may_choose_worm(const MatchState& match, std::uint32_t /*team*/) const {
    return match.data.frame.worm_select != 0;
}

void SequentialTeamTurnPolicy::set_worm_choice(MatchState& match, std::uint32_t /*team*/, bool allowed) const {
    match.data.frame.worm_select = allowed ? 1 : 0;
}

void SequentialTeamTurnPolicy::clear_worm_choice_on_key(MatchState& match, std::uint32_t /*team*/) const {
    match.data.frame.worm_select = 0;
}

bool SequentialTeamTurnPolicy::blocks_action(MatchState& /*match*/, std::uint32_t /*team*/, MessageId /*id*/) const {
    return false;
}

bool SequentialTeamTurnPolicy::blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                    std::uint32_t /*team*/) const {
    return turn.retreat_active != 0 && match.settings.rules().retreat_blocks_weapon_select();
}

}  // namespace wh::sim
