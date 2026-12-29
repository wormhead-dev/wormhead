// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/simultaneous_team_turn_policy.hh>

#include <manager/manager_sound.hh>
#include <match/simultaneous_turns.hh>

#include <wh/math/wrapping.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/simultaneous_turns.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/worm.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <variant>

namespace wh::sim {

namespace {

// Whether each team in the window has a clock of its own (IMMEDIATE).
bool keeps_own_clocks(const MatchState& match) { return simultaneous_turn(match) && immediate_turn_end(match); }

// Whether `team`'s own clock runs in this frame, as the turn's does in a
// sequential turn: not in the hot seat delay, once the worm is done or, when
// the scheme says so, while the worm acts.
bool team_clock_runs(const MatchState& match, std::uint32_t team) {
    if (!simultaneous_clock_shown(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.timer_held != 0 || team_turn.worm_turn_ended != 0) {
        return false;
    }

    const TeamRecord& record = match.data.teams.teams[team - 1];
    return !match.settings.timer_waits_for_worm || record.active_worm < 1 || record.active_worm > record.worms.size() ||
           record.worms[record.active_worm - 1].turn_running == 0;
}

// The team in the window whose own object, or whose worm, sent `message`; 0
// for none.
std::uint32_t sender_team(const MatchState& match, const Message& message) {
    const auto* const node = message.sender == NO_OBJECT ? nullptr : match.objects.find(message.sender);
    if (node == nullptr) {
        return 0;
    }

    std::uint32_t team = 0;
    if (const auto* const sender = std::get_if<Team>(&node->kind)) {
        team = static_cast<std::uint32_t>(sender->block.team);
    } else if (const auto* const worm = std::get_if<Worm>(&node->kind)) {
        team = worm->block.team;
    }

    return simultaneous_plays(match, team) ? team : 0;
}

}  // namespace

bool SimultaneousTeamTurnPolicy::timer_runs(MatchState& match, const ManagerTurnBlock& turn) const {
    if (!simultaneous_turn(match)) {
        return sequential_.timer_runs(match, turn);
    }

    if (immediate_turn_end(match)) {
        bool runs = false;
        for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
            runs = runs || team_clock_runs(match, team);
        }

        return runs;
    }

    return turn.timer_frozen == 0 && match.simultaneous_turns.value().ending == 0;
}

void SimultaneousTeamTurnPolicy::count_turn_time(ManagerTurnBlock& turn, MatchDelivery& delivery) const {
    MatchState& match = delivery.context();
    if (!keeps_own_clocks(match)) {
        sequential_.count_turn_time(turn, delivery);
        return;
    }

    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (team_clock_runs(match, team)) {
            std::int32_t& time_left_ms = match.simultaneous_turns.value().teams[team - 1].time_left_ms;
            time_left_ms = std::max(math::wrapping_sub(time_left_ms, FRAME_MS), std::int32_t{0});
        }
    }

    const std::int32_t shown_before = turn.turn_time_left_ms;
    show_team_clocks(match, turn);
    if (shown_before != 0 && turn.turn_time_left_ms == 0) {
        queue_countdown_tick(delivery, 0);
    }
}

void SimultaneousTeamTurnPolicy::hold_turn_time(MatchState& match, ManagerTurnBlock& turn, std::uint32_t team,
                                                bool held) const {
    if (!keeps_own_clocks(match) || !simultaneous_plays(match, team)) {
        sequential_.hold_turn_time(match, turn, team, held);
        return;
    }

    match.simultaneous_turns.value().teams[team - 1].timer_held = held ? 1 : 0;
    show_team_clocks(match, turn);
}

std::int32_t& SimultaneousTeamTurnPolicy::turn_time_left_ms(MatchState& match, ManagerTurnBlock& turn,
                                                            std::uint32_t team) const {
    if (keeps_own_clocks(match) && simultaneous_plays(match, team)) {
        return match.simultaneous_turns.value().teams[team - 1].time_left_ms;
    }

    return turn.turn_time_left_ms;
}

std::uint32_t& SimultaneousTeamTurnPolicy::turn_time_doublings(MatchState& match, ManagerTurnBlock& turn,
                                                               std::uint32_t team) const {
    if (keeps_own_clocks(match) && simultaneous_plays(match, team)) {
        return match.simultaneous_turns.value().teams[team - 1].time_doublings;
    }

    return turn.turn_time_doublings;
}

std::uint32_t SimultaneousTeamTurnPolicy::message_team(const MatchState& match, const ManagerTurnBlock& turn,
                                                       const Message& message) const {
    const std::uint32_t team = keeps_own_clocks(match) ? sender_team(match, message) : 0;
    return team != 0 ? team : turn.last_team;
}

std::uint32_t& SimultaneousTeamTurnPolicy::retreat_time_ms(MatchState& match, ManagerTurnBlock& turn,
                                                           std::uint32_t team) const {
    if (simultaneous_turn(match)) {
        return match.simultaneous_turns.value().teams[team - 1].retreat_time_ms;
    }

    return sequential_.retreat_time_ms(match, turn, team);
}

bool SimultaneousTeamTurnPolicy::retreat_runs(const MatchState& match, const ManagerTurnBlock& turn,
                                              std::uint32_t team) const {
    if (!simultaneous_turn(match)) {
        return sequential_.retreat_runs(match, turn, team);
    }

    return simultaneous_plays(match, team) && match.simultaneous_turns.value().teams[team - 1].retreat_active != 0;
}

bool SimultaneousTeamTurnPolicy::may_choose_worm(const MatchState& match, std::uint32_t team) const {
    return ::wh::sim::may_choose_worm(match, team);
}

void SimultaneousTeamTurnPolicy::set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) const {
    ::wh::sim::set_worm_choice(match, team, allowed);
}

void SimultaneousTeamTurnPolicy::clear_worm_choice_on_key(MatchState& match, std::uint32_t team) const {
    ::wh::sim::set_worm_choice(match, team, false);
}

bool SimultaneousTeamTurnPolicy::blocks_action(MatchState& match, std::uint32_t team, MessageId id) const {
    return simultaneous_blocks_action(match, team, id);
}

bool SimultaneousTeamTurnPolicy::blocks_weapon_select(const MatchState& match, const ManagerTurnBlock& turn,
                                                      std::uint32_t team) const {
    if (!simultaneous_turn(match)) {
        return sequential_.blocks_weapon_select(match, turn, team);
    }

    if (team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    return team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0;
}

}  // namespace wh::sim
