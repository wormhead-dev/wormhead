// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn windows: starting every team in play in the
// same window, ending each team's turn consistently, keeping the window's
// side state out of WA's stream and folding it only into a WORMHEAD match's
// checksum.
#include <match/realtime.hh>

#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <teams/team_records.hh>

#include <wh/sim/checksum/sync_hash.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

namespace {

std::uint8_t team_bit(std::uint32_t team) { return static_cast<std::uint8_t>(1U << (team - 1U)); }

bool in_play(const MatchState& match, std::uint32_t team) {
    const TeamRecord& record = match.data.teams.teams[team - 1];
    if (record.eliminated != 0 || record.worm_count <= 0 ||
        match.settings.roster[static_cast<std::size_t>(team - 1)].passive != 0) {
        return false;
    }

    const auto count =
        static_cast<std::size_t>(std::clamp(record.worm_count, 0, static_cast<std::int32_t>(record.worms.size())));
    std::uint32_t health = 0;

    for (std::size_t worm = 0; worm < count; ++worm) {
        health += static_cast<std::uint32_t>(record.worms[worm].health);
    }

    return static_cast<std::int32_t>(health) > 0;
}

bool active_rules(const MatchState& match) {
    return match.settings.rules().wormhead() && match.wormhead_rules && any_rule(match.wormhead_rules.value());
}

void put_word(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t at = 0; at < 4; ++at) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * at)));
    }
}

void close_window(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ManagerTurnBlock& turn = manager.turn;
    turn.retreat_expired = 0;
    turn.retreat_active = 0;
    turn.retreat_time_ms = 0;
    turn.team = 0;
    turn.worm = 0;
    turn.worm_turn_ended = 0;
    turn.crate_shower_left = 0;
    turn.timer_target = 0;
    reset_focus(delivery, ALL_FOCUS_REASONS);
    if (match.settings.round_ends_with_turn) {
        match.data.random.game_state = GameState::OVER;
    }

    match.data.frame.turn_team = 0;
    turn.turn_end_phase = 1;
}

}  // namespace

void enable_realtime(MatchState& match) { match.realtime.emplace(); }

bool realtime_active(const MatchState& match) {
    if (!active_rules(match)) {
        return false;
    }

    const WormheadRules& rules = match.wormhead_rules.value();
    return rules.turn_mode == WormheadTurnMode::SIMULTANEOUS && rules.turn_end == WormheadTurnEndPolicy::SETTLE;
}

bool realtime_turn(const MatchState& match) {
    return realtime_active(match) && match.realtime.has_value() && match.realtime.value().playing != 0;
}

bool realtime_plays(const MatchState& match, std::uint32_t team) {
    return team >= 1 && team <= REALTIME_TEAM_SLOTS && realtime_turn(match) &&
           (match.realtime.value().playing & team_bit(team)) != 0;
}

bool may_choose_worm(const MatchState& match, std::uint32_t team) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        return match.data.frame.worm_select != 0;
    }

    return realtime_plays(match, team) && (match.realtime.value().choosing_worm & team_bit(team)) != 0;
}

void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) {
    if (!realtime_turn(match) || team == match.data.frame.turn_team) {
        match.data.frame.worm_select = allowed ? 1 : 0;
        return;
    }

    if (realtime_plays(match, team)) {
        const std::uint8_t bit = team_bit(team);
        std::uint8_t& choosing = match.realtime.value().choosing_worm;
        choosing = static_cast<std::uint8_t>(allowed ? choosing | bit : choosing & static_cast<std::uint8_t>(~bit));
    }
}

bool realtime_settled(const MatchState& match) {
    if (!realtime_active(match)) {
        return true;
    }

    if (match.data.frame.physics_countdown != 0 || match.transient.lose_control_timer != 0) {
        return false;
    }

    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, REALTIME_TEAM_SLOTS);
    for (std::uint32_t team = 1; team <= teams; ++team) {
        const ObjectId id = find_team(match.objects, static_cast<std::int32_t>(team));
        const auto* const node = id == NO_OBJECT ? nullptr : match.objects.find(id);
        const Team* const object = node == nullptr ? nullptr : std::get_if<Team>(&node->kind);
        if (object != nullptr &&
            (object->block.busy != 0 || object->block.walking_shots > 0 || object->block.detonators_out > 0)) {
            return false;
        }
    }

    return true;
}

void start_realtime_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_active(match)) {
        return;
    }

    ManagerTurnBlock& turn = manager.turn;
    if (turn.team == 0 || turn.cursors.placing_worms != 0 || match.data.random.game_state == GameState::FAULT) {
        if (match.realtime) {
            match.realtime.value().playing = 0;
            match.realtime.value().choosing_worm = 0;
            match.realtime.value().ending = 0;
        }

        return;
    }

    RealtimeState& state = match.realtime.has_value() ? match.realtime.value() : match.realtime.emplace();
    state = RealtimeState{};
    state.playing = team_bit(turn.team);
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, REALTIME_TEAM_SLOTS);

    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (team == turn.team || !in_play(match, team)) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        state.playing = static_cast<std::uint8_t>(state.playing | team_bit(team));
        if (starts_with_worm_choice(match, team)) {
            state.choosing_worm = static_cast<std::uint8_t>(state.choosing_worm | team_bit(team));
        }

        send_registered(delivery, number, RegistryKind::TEAM, NextWorm{.team = number});
        send_manager(delivery, TurnStarts{.team = number});
        if (match.data.random.game_state == GameState::FAULT) {
            state.playing = static_cast<std::uint8_t>(state.playing & static_cast<std::uint8_t>(~team_bit(team)));
            state.choosing_worm =
                static_cast<std::uint8_t>(state.choosing_worm & static_cast<std::uint8_t>(~team_bit(team)));
            return;
        }

        send_manager(delivery, TurnStarted{.team = number});
    }
}

void end_realtime_team(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    if (!realtime_turn(match) || team < 1 || team > REALTIME_TEAM_SLOTS || !realtime_plays(match, team)) {
        return;
    }

    RealtimeState& state = match.realtime.value();
    RealtimeTeamTurn& turn_state = state.teams[team - 1];
    const auto number = static_cast<std::int32_t>(team);
    send_manager(delivery, TurnEnds{.team = number});
    static_cast<void>(send_registered(delivery, number, RegistryKind::TEAM, WormTurnOver{.team = number}));
    static_cast<void>(send_registered(delivery, number, RegistryKind::TEAM, RetreatEnds{.team = number}));
    turn_state.retreat_expired = 0;
    turn_state.retreat_active = 0;
    turn_state.retreat_time_ms = 0;
    turn_state.worm_turn_ended = 0;
    state.playing = static_cast<std::uint8_t>(state.playing & static_cast<std::uint8_t>(~team_bit(team)));
    state.choosing_worm = static_cast<std::uint8_t>(state.choosing_worm & static_cast<std::uint8_t>(~team_bit(team)));

    if (state.playing == 0) {
        state.ending = 0;
        close_window(manager, delivery);
    }
}

void end_realtime_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!realtime_turn(match)) {
        return;
    }

    const std::uint8_t playing = match.realtime.value().playing;
    const std::uint32_t holder = manager.turn.team;
    if (holder >= 1 && holder <= REALTIME_TEAM_SLOTS && (playing & team_bit(holder)) != 0) {
        end_realtime_team(manager, delivery, holder);
    }

    for (std::uint32_t team = 1; team <= REALTIME_TEAM_SLOTS; ++team) {
        if (team == holder || (playing & team_bit(team)) == 0) {
            continue;
        }

        end_realtime_team(manager, delivery, team);
    }
}

std::uint32_t realtime_checksum(const MatchState& match) {
    if (!active_rules(match) || !match.realtime.has_value()) {
        return 0;
    }

    const RealtimeState& state = match.realtime.value();
    std::vector<std::uint8_t> bytes{state.playing, state.choosing_worm, state.ending, 0};

    for (const RealtimeTeamTurn& team : state.teams) {
        bytes.push_back(team.worm_turn_ended);
        bytes.push_back(team.shot_ended_turn);
        bytes.push_back(team.fired);
        bytes.push_back(team.retreat_expired);
        bytes.push_back(team.retreat_active);
        put_word(bytes, team.retreat_time_ms);
        put_word(bytes, team.retreat_time_total_ms);
    }

    return hash_bytes(bytes);
}

}  // namespace wh::sim
