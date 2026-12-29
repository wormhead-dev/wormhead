// SPDX-License-Identifier: GPL-3.0-or-later
#include <turn/simultaneous_shot_policy.hh>

#include <match/simultaneous_turns.hh>

#include <wh/sim/state/manager.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

bool SimultaneousShotPolicy::shot_available(const MatchState& match, std::uint32_t team, ids::Weapon weapon,
                                            bool repeat_shot) const {
    return simultaneous_shot_available(match, team, weapon, repeat_shot);
}

bool SimultaneousShotPolicy::take_reserved_ammo(MatchState& match, std::uint32_t team) const {
    return take_simultaneous_ammo(match, team);
}

bool SimultaneousShotPolicy::rope_rethrow_starts_new_shot(const MatchState& /*match*/) const { return false; }

void SimultaneousShotPolicy::resolve_damage_source(const MatchState& match, const ManagerTurnBlock& turn,
                                                   std::int32_t& shooter_team, std::int32_t& shooter_worm,
                                                   bool& environmental) const {
    if (turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        environmental = false;
        return;
    }

    const SimultaneousTurnState& state = match.simultaneous_turns.value();
    environmental = state.source_environmental != 0;
    shooter_team = state.source_team;
    shooter_worm = state.source_worm;
    if (environmental && (shooter_team == 0 || shooter_worm == 0)) {
        // An environmental blast with no source of its own still records
        // its damage as the turn's last shown shooter does.
        shooter_team = static_cast<std::int32_t>(turn.last_team);
        shooter_worm = static_cast<std::int32_t>(turn.last_worm);
    }
}

void SimultaneousShotPolicy::record_shot_damage(MatchState& match, const ManagerTurnBlock& turn,
                                                std::uint32_t shooter_team, std::uint32_t shooter_worm,
                                                std::uint32_t damage, bool kill, bool environmental) const {
    if (environmental || turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        return;
    }

    if (!add_simultaneous_shot_damage(match, shooter_team, shooter_worm, damage, kill)) {
        SimultaneousTeamTurn& team_turn = match.simultaneous_turns.value().teams[shooter_team - 1];
        team_turn.damage_dealt += damage;
        if (kill) {
            ++team_turn.kills;
        }
    }
}

void SimultaneousShotPolicy::finish_shot_stats(MatchState& match) const { finish_simultaneous_shot_stats(match); }

bool SimultaneousShotPolicy::self_kill_shot_ended(const MatchState& match, const ManagerTurnBlock& turn,
                                                  std::uint32_t team) const {
    if (turn.cursors.placing_worms != 0 || !match.simultaneous_turns.has_value()) {
        return turn.shot_ended_turn != 0;
    }

    return match.simultaneous_turns.value().teams[team - 1].shot_ended_turn != 0;
}

void SimultaneousShotPolicy::clear_damage_source(MatchState& match) const { clear_simultaneous_source(match); }

bool SimultaneousShotPolicy::opens_strike_scope(const MatchState& match) const {
    return match.simultaneous_turns.has_value() && match.simultaneous_turns.value().source_depth == 0;
}

std::uint32_t SimultaneousShotPolicy::mine_shot_worm(const MatchState& match, const MineBlock& mine) const {
    if (mine.launch.worm == 0 || !match.simultaneous_turns.has_value() ||
        mine.registered_frame < match.simultaneous_turns.value().window_start_frame) {
        return 0;
    }

    return static_cast<std::uint32_t>(mine.launch.worm);
}

void SimultaneousShotPolicy::begin_attack_binding(MatchState& match, ShotPolicy::AttackBindingState& state,
                                                  std::uint32_t worm, bool environmental, std::int32_t source_team,
                                                  bool preserve) const {
    state = {};
    if (!match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& simultaneous = match.simultaneous_turns.value();
    state.active = true;
    state.previous_worm = simultaneous.attack_worm;
    state.previous_team = simultaneous.attack_team;
    state.previous_environmental = simultaneous.attack_environmental;
    const bool attribution =
        environmental && source_team >= 1 && source_team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);
    simultaneous.attack_worm =
        (!environmental || attribution) && worm >= 1 && worm <= 8 ? static_cast<std::uint8_t>(worm) : std::uint8_t{0};
    simultaneous.attack_team =
        attribution && simultaneous.attack_worm != 0 ? static_cast<std::uint8_t>(source_team) : std::uint8_t{0};
    simultaneous.attack_environmental =
        environmental ? (preserve ? std::uint8_t{2} : std::uint8_t{1}) : std::uint8_t{0};
}

void SimultaneousShotPolicy::end_attack_binding(MatchState& match, const ShotPolicy::AttackBindingState& state) const {
    if (!state.active) {
        return;
    }

    SimultaneousTurnState& simultaneous = match.simultaneous_turns.value();
    simultaneous.attack_worm = state.previous_worm;
    simultaneous.attack_team = state.previous_team;
    simultaneous.attack_environmental = state.previous_environmental;
}

void SimultaneousShotPolicy::begin_attack_scope(MatchState& match, ShotPolicy::AttackScopeState& scope,
                                                std::int32_t team) const {
    scope = {};
    if (!match.simultaneous_turns.has_value()) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    scope.active = true;
    scope.previous_team = state.source_team;
    scope.previous_worm = state.source_worm;
    scope.previous_shot = state.source_shot;
    scope.previous_depth = state.source_depth;
    scope.previous_environmental = state.source_environmental;
    const bool valid_team = team >= 1 && team <= static_cast<std::int32_t>(SIMULTANEOUS_TEAM_SLOTS);

    if (state.attack_environmental != 0) {
        state.source_depth = scope.previous_depth + 1;
        state.source_shot = 0;
        state.source_environmental = 1;
        if (state.attack_team != 0) {
            state.source_team = state.attack_team;
            state.source_worm = state.attack_worm;
        } else if (state.attack_environmental == 1 && valid_team) {
            scope.selected_team = static_cast<std::uint8_t>(team);
            const std::uint8_t shooter = state.teams[static_cast<std::size_t>(scope.selected_team - 1)].shooter_worm;
            if (shooter != 0) {
                state.source_team = scope.selected_team;
                state.source_worm = shooter;
            } else {
                state.source_team = scope.previous_team;
                state.source_worm = scope.previous_worm;
            }
        } else {
            state.source_team = scope.previous_team;
            state.source_worm = scope.previous_worm;
        }
        return;
    }

    if (valid_team) {
        scope.selected_team = static_cast<std::uint8_t>(team);
        scope.selected_shot = begin_simultaneous_attack(match, scope.selected_team, state.attack_worm);
    } else {
        state.source_team = 0;
        state.source_worm = 0;
        state.source_shot = 0;
        state.source_depth = scope.previous_depth + 1;
        state.source_environmental = 0;
    }
}

void SimultaneousShotPolicy::end_attack_scope(MatchState& match, ShotPolicy::AttackScopeState& scope) const {
    if (!scope.active) {
        return;
    }

    SimultaneousTurnState& state = match.simultaneous_turns.value();
    if (scope.selected_shot != 0) {
        const bool advanced = finish_simultaneous_attack(match, scope.selected_team, scope.selected_shot);
        if (advanced && scope.previous_depth == 0 && scope.previous_team == scope.selected_team) {
            state.source_environmental = 0;
            return;
        }
    }

    restore_simultaneous_source(match, scope.previous_team, scope.previous_worm, scope.previous_shot,
                                scope.previous_depth, scope.previous_environmental != 0);
}

}  // namespace wh::sim
