// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn windows: starting every team in play in the
// same window, ending each team's turn consistently, keeping the window's
// side state out of WA's stream and folding it only into a WORMHEAD match's
// checksum.
#include <match/simultaneous_turns.hh>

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
    match.simultaneous_turns.value().expired = 0;
    match.simultaneous_turns.value().crate_shower_team = 0;
}

}  // namespace

void enable_simultaneous_turns(MatchState& match) { match.simultaneous_turns.emplace(); }

bool simultaneous_active(const MatchState& match) {
    if (!active_rules(match)) {
        return false;
    }

    const WormheadRules& rules = match.wormhead_rules.value();
    return rules.turn_mode == WormheadTurnMode::SIMULTANEOUS && rules.turn_end == WormheadTurnEndPolicy::SETTLE;
}

bool simultaneous_turn(const MatchState& match) {
    return simultaneous_active(match) && match.simultaneous_turns.has_value() &&
           match.simultaneous_turns.value().playing != 0;
}

bool simultaneous_plays(const MatchState& match, std::uint32_t team) {
    return team >= 1 && team <= SIMULTANEOUS_TEAM_SLOTS && simultaneous_turn(match) &&
           (match.simultaneous_turns.value().playing & team_bit(team)) != 0;
}

bool may_choose_worm(const MatchState& match, std::uint32_t team) {
    if (!simultaneous_turn(match)) {
        return match.data.frame.worm_select != 0;
    }

    if (!simultaneous_plays(match, team)) {
        return false;
    }

    if (team == match.data.frame.turn_team) {
        return match.data.frame.worm_select != 0;
    }

    return (match.simultaneous_turns.value().choosing_worm & team_bit(team)) != 0;
}

void set_worm_choice(MatchState& match, std::uint32_t team, bool allowed) {
    if (!simultaneous_turn(match)) {
        match.data.frame.worm_select = allowed ? 1 : 0;
        return;
    }

    if (!simultaneous_plays(match, team)) {
        return;
    }

    if (team == match.data.frame.turn_team) {
        match.data.frame.worm_select = allowed ? 1 : 0;
        return;
    }

    const std::uint8_t bit = team_bit(team);
    std::uint8_t& choosing = match.simultaneous_turns.value().choosing_worm;
    choosing = static_cast<std::uint8_t>(allowed ? choosing | bit : choosing & static_cast<std::uint8_t>(~bit));
}

bool simultaneous_settled(const MatchState& match) {
    if (!simultaneous_active(match)) {
        return true;
    }

    if (match.data.frame.physics_countdown != 0 || match.transient.lose_control_timer != 0) {
        return false;
    }

    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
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

void start_simultaneous_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!simultaneous_active(match)) {
        return;
    }

    ManagerTurnBlock& turn = manager.turn;
    if (turn.team == 0 || turn.cursors.placing_worms != 0 || match.data.random.game_state == GameState::FAULT) {
        if (match.simultaneous_turns) {
            match.simultaneous_turns.value().playing = 0;
            match.simultaneous_turns.value().choosing_worm = 0;
            match.simultaneous_turns.value().ending = 0;
        }

        return;
    }

    SimultaneousTurnState& state =
        match.simultaneous_turns.has_value() ? match.simultaneous_turns.value() : match.simultaneous_turns.emplace();
    state = SimultaneousTurnState{};
    state.playing = team_bit(turn.team);
    state.teams[turn.team - 1].worm = static_cast<std::uint8_t>(turn.worm);
    state.teams[turn.team - 1].shooter_worm = static_cast<std::uint8_t>(turn.worm);
    state.source_team = static_cast<std::uint8_t>(turn.team);
    state.source_worm = static_cast<std::uint8_t>(turn.worm);
    team_record(match, turn.team).flags &= ~0x17u;
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);

    for (std::uint32_t team = 1; team <= teams; ++team) {
        if (team == turn.team || !in_play(match, team)) {
            continue;
        }

        const auto number = static_cast<std::int32_t>(team);
        team_record(match, team).flags &= ~0x17u;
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
        const auto active = static_cast<std::uint8_t>(team_record(match, team).active_worm);
        state.teams[team - 1].worm = active;
        state.teams[team - 1].shooter_worm = active;
    }
}

void end_simultaneous_team(Manager& manager, MatchDelivery& delivery, std::uint32_t team) {
    MatchState& match = delivery.context();
    if (!simultaneous_turn(match) || team < 1 || team > SIMULTANEOUS_TEAM_SLOTS || !simultaneous_plays(match, team)) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    SimultaneousTeamTurn& turn_state = state.teams[team - 1];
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

void end_simultaneous_turns(Manager& manager, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    if (!simultaneous_turn(match)) {
        return;
    }

    const std::uint8_t playing = match.simultaneous_turns.value().playing;
    const std::uint32_t holder = manager.turn.team;
    if (holder >= 1 && holder <= SIMULTANEOUS_TEAM_SLOTS && (playing & team_bit(holder)) != 0) {
        end_simultaneous_team(manager, delivery, holder);
    }

    for (std::uint32_t team = 1; team <= SIMULTANEOUS_TEAM_SLOTS; ++team) {
        if (team == holder || (playing & team_bit(team)) == 0) {
            continue;
        }

        end_simultaneous_team(manager, delivery, team);
    }
}

std::uint32_t simultaneous_checksum(const MatchState& match) {
    if (!active_rules(match) || !match.simultaneous_turns.has_value()) {
        return 0;
    }

    const SimultaneousTurnState& state = match.simultaneous_turns.value();
    std::vector<std::uint8_t> bytes{state.playing,     state.choosing_worm, state.ending,           state.expired,
                                    state.source_team, state.source_worm,   state.crate_shower_team};

    for (const SimultaneousTeamTurn& team : state.teams) {
        bytes.push_back(team.worm_turn_ended);
        bytes.push_back(team.shot_ended_turn);
        bytes.push_back(team.fired);
        bytes.push_back(team.retreat_expired);
        bytes.push_back(team.retreat_active);
        bytes.push_back(team.reserved_weapon);
        bytes.push_back(team.worm);
        bytes.push_back(team.shooter_worm);
        put_word(bytes, team.retreat_time_ms);
        put_word(bytes, team.retreat_time_total_ms);
        put_word(bytes, team.damage_dealt);
        put_word(bytes, team.kills);
        for (const std::uint32_t damage : team.turn_damage_dealt) {
            put_word(bytes, damage);
        }
        for (const std::uint32_t kills : team.turn_kills) {
            put_word(bytes, kills);
        }
    }

    return hash_bytes(bytes);
}

bool reserve_simultaneous_ammo(MatchState& match, std::uint32_t team, ids::Weapon weapon) {
    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    const auto kind = static_cast<std::uint8_t>(std::to_underlying(weapon));
    if (team_turn.reserved_weapon == kind) {
        return true;
    }

    if (available_ammo(match, team, weapon) == 0) {
        return false;
    }

    AllianceInventory& inventory = inventory_of(match, team);
    std::int32_t& count = inventory.counts[weapon_index(weapon)];
    if (count > 0) {
        --count;
    }

    team_turn.reserved_weapon = kind;
    return true;
}

bool simultaneous_shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return true;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    return team_turn.reserved_weapon == static_cast<std::uint8_t>(std::to_underlying(weapon)) ||
           available_ammo(match, team, weapon) != 0;
}

bool take_simultaneous_ammo(MatchState& match, std::uint32_t team) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return false;
    }

    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.reserved_weapon == 0) {
        return false;
    }

    team_turn.reserved_weapon = 0;
    return true;
}

void finish_simultaneous_team_shot(MatchState& match, std::uint32_t team) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return;
    }

    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.fired != 0) {
        const auto worm = static_cast<std::uint32_t>(team_turn.shooter_worm);
        if (worm >= 1 && worm <= 8) {
            WormRecord& record = worm_record(match, team, worm);
            ++record.shots_fired;
            if (team_turn.damage_dealt == 0) {
                ++record.shots_missed;
            }

            const auto index = static_cast<std::size_t>(worm - 1);
            team_turn.turn_damage_dealt[index] += team_turn.damage_dealt;
            team_turn.turn_kills[index] += team_turn.kills;
            if (team_turn.turn_kills[index] > static_cast<std::uint32_t>(record.most_kills_in_a_turn)) {
                record.most_kills_in_a_turn = static_cast<std::int32_t>(team_turn.turn_kills[index]);
            }

            if (team_turn.turn_damage_dealt[index] > static_cast<std::uint32_t>(record.most_damage_in_a_turn)) {
                record.most_damage_in_a_turn = static_cast<std::int32_t>(team_turn.turn_damage_dealt[index]);
            }
        }
    }

    team_turn.fired = 0;
    team_turn.damage_dealt = 0;
    team_turn.kills = 0;
}

void finish_simultaneous_shot_stats(MatchState& match) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return;
    }

    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    for (std::uint32_t team = 1; team <= teams; ++team) {
        finish_simultaneous_team_shot(match, team);
    }
}

bool simultaneous_blocks_action(MatchState& match, std::uint32_t team, MessageId id) {
    if (!simultaneous_turn(match) || match.simultaneous_turns.value().expired == 0) {
        return false;
    }

    if (!simultaneous_plays(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0) {
        return false;
    }

    if (id != MessageId::FIRE && id != MessageId::FIRE_RELEASED) {
        return true;
    }

    const std::uint32_t active = team_record(match, team).active_worm;
    return active < 1 || active > 8 || worm_record(match, team, active).turn_running == 0;
}

}  // namespace wh::sim
