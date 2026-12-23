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

std::uint32_t first_unfinalized_shot(const SimultaneousTeamTurn& turn) {
    for (std::uint32_t index = 1; index <= turn.shots.size(); ++index) {
        if (turn.shots[index - 1].finalized == 0) {
            return index;
        }
    }

    return 0;
}

std::uint32_t first_unresolved_shot(const SimultaneousTeamTurn& turn) {
    for (std::uint32_t index = 1; index <= turn.shots.size(); ++index) {
        if (turn.shots[index - 1].finalized == 0 && turn.shots[index - 1].resolved == 0) {
            return index;
        }
    }

    return 0;
}

std::uint32_t first_shot_for_worm(const SimultaneousTeamTurn& turn, std::uint32_t worm) {
    for (std::uint32_t index = 1; index <= turn.shots.size(); ++index) {
        if (turn.shots[index - 1].finalized == 0 && turn.shots[index - 1].worm == worm) {
            return index;
        }
    }

    return 0;
}

void apply_shot_statistics(MatchState& match, std::uint32_t team, SimultaneousTeamTurn& turn, std::uint32_t worm,
                           std::uint32_t damage_dealt, std::uint32_t kills) {
    if (worm < 1 || worm > 8) {
        return;
    }

    WormRecord& record = worm_record(match, team, worm);
    ++record.shots_fired;
    if (damage_dealt == 0) {
        ++record.shots_missed;
    }

    const auto index = static_cast<std::size_t>(worm - 1);
    turn.turn_damage_dealt[index] += damage_dealt;
    turn.turn_kills[index] += kills;
    if (turn.turn_kills[index] > static_cast<std::uint32_t>(record.most_kills_in_a_turn)) {
        record.most_kills_in_a_turn = static_cast<std::int32_t>(turn.turn_kills[index]);
    }

    if (turn.turn_damage_dealt[index] > static_cast<std::uint32_t>(record.most_damage_in_a_turn)) {
        record.most_damage_in_a_turn = static_cast<std::int32_t>(turn.turn_damage_dealt[index]);
    }
}

void finalize_shot(MatchState& match, std::uint32_t team, SimultaneousTeamTurn& turn, SimultaneousShot& shot) {
    shot.finalized = 1;
    apply_shot_statistics(match, team, turn, shot.worm, shot.damage_dealt, shot.kills);
}

void sync_legacy_source(MatchState& match, std::uint32_t team, std::uint32_t shot_index) {
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    SimultaneousTeamTurn& turn = state.teams[team - 1];
    const SimultaneousShot& shot = turn.shots[shot_index - 1];
    turn.shooter_worm = shot.worm;
    turn.damage_dealt = shot.damage_dealt;
    turn.kills = shot.kills;
    turn.fired = first_unfinalized_shot(turn) != 0 ? 1 : 0;
}

void set_source_to_shot(MatchState& match, std::uint32_t team, std::uint32_t shot_index) {
    SimultaneousTurnState& state = match.simultaneous_turns.value();
    state.source_team = static_cast<std::uint8_t>(team);
    state.source_shot = shot_index;
    state.source_worm = static_cast<std::uint8_t>(state.teams[team - 1].shots[shot_index - 1].worm);
    sync_legacy_source(match, team, shot_index);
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
    state.window_start_frame = static_cast<std::int32_t>(match.data.frame.frame);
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
    std::vector<std::uint8_t> bytes{state.playing,
                                    state.choosing_worm,
                                    state.ending,
                                    state.expired,
                                    state.source_team,
                                    state.source_worm,
                                    state.crate_shower_team,
                                    state.attack_worm,
                                    state.attack_team,
                                    state.attack_environmental,
                                    state.source_environmental};
    put_word(bytes, state.source_shot);
    put_word(bytes, state.source_depth);
    put_word(bytes, static_cast<std::uint32_t>(state.window_start_frame));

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
        put_word(bytes, static_cast<std::uint32_t>(team.shots.size()));
        for (const SimultaneousShot& shot : team.shots) {
            bytes.push_back(shot.worm);
            bytes.push_back(shot.resolved);
            bytes.push_back(shot.finalized);
            put_word(bytes, shot.damage_dealt);
            put_word(bytes, shot.kills);
        }
    }

    return hash_bytes(bytes);
}

bool reserve_simultaneous_ammo(MatchState& match, std::uint32_t team, ids::Weapon weapon, bool repeat_shot) {
    SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (repeat_shot) {
        // A repeated weapon's later shot takes one more round from the
        // alliance; the team takes it as it owes it.
        return available_ammo(match, team, weapon) != 0;
    }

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

bool simultaneous_shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon, bool repeat_shot) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return true;
    }

    if (repeat_shot) {
        return available_ammo(match, team, weapon) != 0;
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

void add_simultaneous_team_shot(MatchState& match, std::uint32_t team, std::uint32_t worm) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return;
    }

    finish_simultaneous_team_shot(match, team);
    SimultaneousTeamTurn& turn = match.simultaneous_turns.value().teams[team - 1];
    turn.shots.push_back(SimultaneousShot{.worm = static_cast<std::uint8_t>(worm)});
    set_source_to_shot(match, team, first_unfinalized_shot(turn));
}

std::uint32_t begin_simultaneous_attack(MatchState& match, std::uint32_t team, std::uint32_t worm) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return 0;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    ++state.source_depth;
    state.source_environmental = 0;
    SimultaneousTeamTurn& turn = state.teams[team - 1];
    std::uint32_t shot = 0;
    if (worm >= 1 && worm <= 8) {
        shot = first_shot_for_worm(turn, worm);
    } else {
        shot = first_unresolved_shot(turn);
        if (shot == 0) {
            shot = first_unfinalized_shot(turn);
        }
    }

    if (shot != 0) {
        set_source_to_shot(match, team, shot);
    } else {
        state.source_team = static_cast<std::uint8_t>(team);
        state.source_shot = 0;
        state.source_worm = static_cast<std::uint8_t>(worm >= 1 && worm <= 8 ? worm : turn.shooter_worm);
    }

    return shot;
}

bool add_simultaneous_shot_damage(MatchState& match, std::uint32_t team, std::uint32_t shooter_worm,
                                  std::uint32_t damage, bool kill) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return false;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    if (state.source_environmental != 0) {
        return false;
    }

    SimultaneousTeamTurn& turn = state.teams[team - 1];
    const std::uint32_t shot_index = state.source_shot;
    if (state.source_team != team || shot_index < 1 || shot_index > turn.shots.size()) {
        return false;
    }

    SimultaneousShot& shot = turn.shots[shot_index - 1];
    if (shot.finalized != 0 || shot.worm != shooter_worm) {
        return false;
    }

    shot.damage_dealt += damage;
    if (kill) {
        ++shot.kills;
    }

    if (state.source_depth == 0) {
        shot.resolved = 1;
        const std::uint32_t next = first_unresolved_shot(turn);
        if (next != 0) {
            set_source_to_shot(match, team, next);
        } else {
            sync_legacy_source(match, team, shot_index);
        }
    } else {
        sync_legacy_source(match, team, shot_index);
    }

    return true;
}

bool finish_simultaneous_attack(MatchState& match, std::uint32_t team, std::uint32_t shot_index) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return false;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    if (state.source_depth != 0) {
        --state.source_depth;
    }

    state.source_environmental = 0;
    SimultaneousTeamTurn& turn = state.teams[team - 1];
    if (shot_index < 1 || shot_index > turn.shots.size()) {
        return false;
    }

    turn.shots[shot_index - 1].resolved = 1;
    const std::uint32_t next = first_unresolved_shot(turn);
    if (next != 0) {
        set_source_to_shot(match, team, next);
        return true;
    }

    return false;
}

void restore_simultaneous_source(MatchState& match, std::uint8_t team, std::uint8_t worm, std::uint32_t shot,
                                 std::uint32_t depth, bool environmental) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    state.source_team = team;
    state.source_worm = worm;
    state.source_shot = shot;
    state.source_depth = depth;
    state.source_environmental = environmental ? 1 : 0;
    if (team >= 1 && team <= SIMULTANEOUS_TEAM_SLOTS) {
        const auto team_index = static_cast<std::size_t>(team - 1);
        if (shot >= 1 && shot <= state.teams[team_index].shots.size()) {
            sync_legacy_source(match, team, shot);
        } else {
            SimultaneousTeamTurn& turn = state.teams[team_index];
            turn.fired = first_unfinalized_shot(turn) != 0 ? 1 : 0;
        }
    }
}

void clear_simultaneous_source(MatchState& match) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    state.source_team = 0;
    state.source_worm = 0;
    state.source_shot = 0;
    state.source_environmental = 0;
}

SimultaneousAttackBinding::SimultaneousAttackBinding(MatchState& match, std::uint32_t worm, bool environmental,
                                                     std::int32_t source_team, bool preserve)
    : match_(match)
    , active_(simultaneous_active(match) && match.simultaneous_turns.has_value()) {
    if (!active_) {
        return;
    }

    SimultaneousTurnState& state = match_.simultaneous_turns.value();
    previous_worm_ = state.attack_worm;
    previous_team_ = state.attack_team;
    previous_environmental_ = state.attack_environmental;
    const bool attribution =
        environmental && source_team >= 1 && source_team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);
    state.attack_worm =
        (!environmental || attribution) && worm >= 1 && worm <= 8 ? static_cast<std::uint8_t>(worm) : std::uint8_t{0};
    state.attack_team =
        attribution && state.attack_worm != 0 ? static_cast<std::uint8_t>(source_team) : std::uint8_t{0};
    state.attack_environmental = environmental ? (preserve ? std::uint8_t{2} : std::uint8_t{1}) : std::uint8_t{0};
}

SimultaneousAttackBinding::~SimultaneousAttackBinding() {
    if (!active_) {
        return;
    }

    SimultaneousTurnState& state = match_.simultaneous_turns.value();
    state.attack_worm = previous_worm_;
    state.attack_team = previous_team_;
    state.attack_environmental = previous_environmental_;
}

SimultaneousAttackScope::SimultaneousAttackScope(MatchState& match, std::int32_t team)
    : match_(match)
    , active_(simultaneous_active(match) && match.simultaneous_turns.has_value()) {
    if (!active_) {
        return;
    }

    SimultaneousTurnState& state = match_.simultaneous_turns.value();
    previous_team_ = state.source_team;
    previous_worm_ = state.source_worm;
    previous_shot_ = state.source_shot;
    previous_depth_ = state.source_depth;
    previous_environmental_ = state.source_environmental;
    const bool valid_team = team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);

    if (state.attack_environmental != 0) {
        state.source_depth = previous_depth_ + 1;
        state.source_shot = 0;
        state.source_environmental = 1;
        if (state.attack_team != 0) {
            state.source_team = state.attack_team;
            state.source_worm = state.attack_worm;
        } else if (state.attack_environmental == 1 && valid_team) {
            selected_team_ = static_cast<std::uint8_t>(team);
            const std::uint8_t shooter = state.teams[static_cast<std::size_t>(selected_team_ - 1)].shooter_worm;
            if (shooter != 0) {
                state.source_team = selected_team_;
                state.source_worm = shooter;
            } else {
                state.source_team = previous_team_;
                state.source_worm = previous_worm_;
            }
        } else {
            state.source_team = previous_team_;
            state.source_worm = previous_worm_;
        }
        return;
    }

    if (valid_team) {
        selected_team_ = static_cast<std::uint8_t>(team);
        selected_shot_ = begin_simultaneous_attack(match_, selected_team_, state.attack_worm);
    } else {
        state.source_team = 0;
        state.source_worm = 0;
        state.source_shot = 0;
        state.source_depth = previous_depth_ + 1;
        state.source_environmental = 0;
    }
}

SimultaneousAttackScope::~SimultaneousAttackScope() {
    if (!active_) {
        return;
    }

    SimultaneousTurnState& state = match_.simultaneous_turns.value();
    if (selected_shot_ != 0) {
        const bool advanced = finish_simultaneous_attack(match_, selected_team_, selected_shot_);
        if (advanced && previous_depth_ == 0 && previous_team_ == selected_team_) {
            state.source_environmental = 0;
            return;
        }
    }

    restore_simultaneous_source(match_, previous_team_, previous_worm_, previous_shot_, previous_depth_,
                                previous_environmental_ != 0);
}

void finish_simultaneous_team_shot(MatchState& match, std::uint32_t team) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value() || team < 1 ||
        team > SIMULTANEOUS_TEAM_SLOTS) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    SimultaneousTeamTurn& team_turn = state.teams[team - 1];
    const bool had_unfinalized = first_unfinalized_shot(team_turn) != 0;
    if (!had_unfinalized) {
        if (team_turn.fired != 0) {
            apply_shot_statistics(match, team, team_turn, team_turn.shooter_worm, team_turn.damage_dealt,
                                  team_turn.kills);
            team_turn.fired = 0;
            team_turn.damage_dealt = 0;
            team_turn.kills = 0;
        }

        if (state.source_team == team) {
            state.source_shot = 0;
        }

        return;
    }

    for (SimultaneousShot& shot : team_turn.shots) {
        if (shot.finalized == 0 && (shot.resolved != 0 || shot.damage_dealt != 0 || shot.kills != 0)) {
            finalize_shot(match, team, team_turn, shot);
        }
    }

    const std::uint32_t remaining = first_unfinalized_shot(team_turn);
    if (remaining != 0) {
        if (state.source_team == team) {
            const bool source_finalized = state.source_shot == 0 || state.source_shot > team_turn.shots.size() ||
                                          team_turn.shots[state.source_shot - 1].finalized != 0;
            if (source_finalized) {
                set_source_to_shot(match, team, remaining);
            } else {
                sync_legacy_source(match, team, state.source_shot);
            }
        } else {
            team_turn.fired = 1;
        }

        return;
    }

    team_turn.fired = 0;
    team_turn.damage_dealt = 0;
    team_turn.kills = 0;
    if (state.source_team == team) {
        state.source_shot = 0;
    }
}

void finish_simultaneous_shot_stats(MatchState& match) {
    if (!simultaneous_active(match) || !match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    const std::uint32_t teams = std::min<std::uint32_t>(match.data.teams.team_count, SIMULTANEOUS_TEAM_SLOTS);
    for (std::uint32_t team = 1; team <= teams; ++team) {
        SimultaneousTeamTurn& team_turn = state.teams[team - 1];
        const bool had_unfinalized = first_unfinalized_shot(team_turn) != 0;
        if (had_unfinalized) {
            for (SimultaneousShot& shot : team_turn.shots) {
                if (shot.finalized == 0) {
                    finalize_shot(match, team, team_turn, shot);
                }
            }
        } else if (team_turn.fired != 0) {
            apply_shot_statistics(match, team, team_turn, team_turn.shooter_worm, team_turn.damage_dealt,
                                  team_turn.kills);
        }

        team_turn.fired = 0;
        team_turn.damage_dealt = 0;
        team_turn.kills = 0;
        if (state.source_team == team) {
            state.source_shot = 0;
        }
    }
}

bool simultaneous_blocks_action(MatchState& match, std::uint32_t team, MessageId id) {
    if (!simultaneous_turn(match)) {
        return false;
    }

    if (!simultaneous_plays(match, team)) {
        return false;
    }

    const SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[team - 1];
    if (team_turn.retreat_active != 0 || team_turn.retreat_time_ms != 0 || team_turn.retreat_expired != 0) {
        return id == MessageId::FIRE || id == MessageId::FIRE_RELEASED || id == MessageId::SET_FUSE ||
               id == MessageId::SET_COUNT || id == MessageId::SET_BOUNCE || id == MessageId::SET_TARGET;
    }

    if (match.simultaneous_turns.value().expired == 0) {
        return false;
    }

    if (id != MessageId::FIRE && id != MessageId::FIRE_RELEASED) {
        return true;
    }

    const std::uint32_t active = team_record(match, team).active_worm;
    return active < 1 || active > 8 || worm_record(match, team, active).turn_running == 0;
}

}  // namespace wh::sim
