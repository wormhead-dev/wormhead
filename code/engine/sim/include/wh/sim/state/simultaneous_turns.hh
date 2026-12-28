// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn window (docs/plans/simultaneous-turns.md, Phase 1a):
// where WA's manager holds one team's turn in ManagerTurnBlock, each team in
// play has its own turn in the same window. The per-team turn marks that
// ManagerTurnBlock cannot hold (each team's retreat and its worm's turn-end
// state) live here, outside WA's stream image, beside the match's WORMHEAD
// rules. A WA match or a sequential game has none of it, and the checksum
// only folds it in under the WORMHEAD active-rules predicate.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

struct MatchState;

// The teams WA's six team records hold.
inline constexpr std::size_t SIMULTANEOUS_TEAM_SLOTS = 6;

// One turn-ending shot in a simultaneous window: its shooter and its own
// statistics until the attack resolves and the shot is counted.
struct SimultaneousShot {
    std::uint8_t worm = 0;
    std::uint8_t resolved = 0;   // the shot's attack has resolved (or damaged)
    std::uint8_t finalized = 0;  // its statistics have been counted
    std::uint32_t damage_dealt = 0;
    std::uint32_t kills = 0;

    friend bool operator==(const SimultaneousShot&, const SimultaneousShot&) = default;
};

// One team's turn state in a simultaneous window: what WA's single
// ManagerTurnBlock keeps for the one team whose turn it is, per team.
struct SimultaneousTeamTurn {
    std::uint8_t worm_turn_ended = 0;  // the team's worm may act no more
    std::uint8_t shot_ended_turn = 0;  // the team's shot ended its turn
    std::uint8_t fired = 0;            // the team's worm fired
    std::uint8_t retreat_expired = 0;  // the team's retreat has run out
    std::uint8_t retreat_active = 0;   // the team's weapon put away starts a retreat
    std::uint8_t reserved_weapon = 0;  // the weapon whose shot took its ammo (0 for none)
    std::uint8_t worm = 0;             // the team's worm in the window (1..8)
    std::uint8_t shooter_worm = 0;     // the worm whose current attack is being resolved
    std::uint32_t retreat_time_ms = 0;
    std::uint32_t retreat_time_total_ms = 0;
    std::uint32_t damage_dealt = 0;  // the current source shot's damage, for its statistics
    std::uint32_t kills = 0;         // the current source shot's kills, for its statistics
    std::array<std::uint32_t, 8> turn_damage_dealt{};  // per worm, its shots' damage this window
    std::array<std::uint32_t, 8> turn_kills{};         // per worm, its shots' kills this window
    std::vector<SimultaneousShot> shots{};              // every turn-ending shot, in order
    // The team's own clock, which only IMMEDIATE keeps: there each team's turn
    // runs out by itself. SETTLE's teams share the manager's clock.
    std::int32_t time_left_ms = 0;
    std::uint32_t time_doublings = 0;
    std::uint8_t timer_held = 0;  // the team waits out its hot seat delay

    friend bool operator==(const SimultaneousTeamTurn& left, const SimultaneousTeamTurn& right) {
        return left.worm_turn_ended == right.worm_turn_ended && left.shot_ended_turn == right.shot_ended_turn &&
               left.fired == right.fired && left.retreat_expired == right.retreat_expired &&
               left.retreat_active == right.retreat_active && left.reserved_weapon == right.reserved_weapon &&
               left.worm == right.worm && left.shooter_worm == right.shooter_worm &&
               left.retreat_time_ms == right.retreat_time_ms &&
               left.retreat_time_total_ms == right.retreat_time_total_ms && left.damage_dealt == right.damage_dealt &&
               left.kills == right.kills && left.turn_damage_dealt == right.turn_damage_dealt &&
               left.turn_kills == right.turn_kills && left.shots == right.shots &&
               left.time_left_ms == right.time_left_ms && left.time_doublings == right.time_doublings &&
               left.timer_held == right.timer_held;
    }
};

// A simultaneous turn window's teams, outside WA's stream. `playing` has a
// bit (team k as bit k - 1) for every team whose turn the window started and
// has not ended; `choosing_worm` has the same bits for teams that may still
// choose which of their worms takes the turn. `ending` is set once the
// window's time has run out and its retreats are playing out; `expired` is
// latched as soon as the time is up, while an action still finishes.
// `source_team` and `source_worm` are the damage resolution's shooter: the
// last valid shot's, or the attack message being delivered.
struct SimultaneousTurnState {
    std::uint8_t playing = 0;
    std::uint8_t choosing_worm = 0;
    std::uint8_t ending = 0;
    std::uint8_t expired = 0;
    std::uint8_t source_team = 0;
    std::uint8_t source_worm = 0;
    std::uint32_t source_shot = 0;   // 1-based index in the source team's shots, 0 for none
    std::uint32_t source_depth = 0;  // nested attack-message deliveries holding a source
    std::uint8_t attack_worm = 0;    // the shooter the attack being sent belongs to (0 for any)
    std::uint8_t attack_team = 0;    // the team an environmental attack belongs to (0 for its blast team)
    std::uint8_t attack_environmental = 0;  // 0 a shot's attack, 1 an environmental blast, 2 one preserving the source
    std::uint8_t source_environmental = 0;  // the damage being resolved is not a shot's
    std::uint8_t crate_shower_team = 0;  // the team whose crate shower is running (0 for the holder)
    std::int32_t window_start_frame = 0;  // the frame the current simultaneous window began
    std::array<SimultaneousTeamTurn, SIMULTANEOUS_TEAM_SLOTS> teams{};

    friend bool operator==(const SimultaneousTurnState& left, const SimultaneousTurnState& right) {
        return left.playing == right.playing && left.choosing_worm == right.choosing_worm &&
               left.ending == right.ending && left.expired == right.expired && left.source_team == right.source_team &&
               left.source_worm == right.source_worm && left.source_shot == right.source_shot &&
               left.source_depth == right.source_depth && left.attack_worm == right.attack_worm &&
               left.attack_team == right.attack_team && left.attack_environmental == right.attack_environmental &&
               left.source_environmental == right.source_environmental &&
               left.crate_shower_team == right.crate_shower_team &&
               left.window_start_frame == right.window_start_frame && left.teams == right.teams;
    }
};

// Turns the simultaneous side state on for `match`, resetting any earlier
// state. The first simultaneous window does this itself.
void enable_simultaneous_turns(MatchState& match);

// Whether `match` uses WORMHEAD's IMMEDIATE turn-end policy: the WORMHEAD
// logic version, active WORMHEAD rules, and `turn_end == IMMEDIATE`.
[[nodiscard]] bool immediate_turn_end(const MatchState& match);

// Whether `match` plays by WORMHEAD's simultaneous turns (with either SETTLE
// or IMMEDIATE turn-end policy): the WORMHEAD logic version, active WORMHEAD
// rules, and `turn_mode == SIMULTANEOUS`. A WA match, a game without active
// rules and a sequential game all stay on WA's path.
[[nodiscard]] bool simultaneous_active(const MatchState& match);

// Whether a simultaneous turn window is under way: active, with at least one
// team whose turn has started and not ended.
[[nodiscard]] bool simultaneous_turn(const MatchState& match);

// Whether `team` has a turn in the current simultaneous window.
[[nodiscard]] bool simultaneous_plays(const MatchState& match, std::uint32_t team);

// Whether `team`'s time in the current window has run out: its own clock under
// IMMEDIATE, the window's under SETTLE.
[[nodiscard]] bool simultaneous_time_over(const MatchState& match, std::uint32_t team);

// Whether `team` still has its turn's time to use: its turn is on and its
// retreat has not begun.
[[nodiscard]] bool simultaneous_clock_shown(const MatchState& match, std::uint32_t team);

// Whether `team` may still choose its worm in the current window.
[[nodiscard]] bool may_choose_worm(const MatchState& match, std::uint32_t team);

// Whether a finished simultaneous window has settled: always true for
// IMMEDIATE turn end and outside simultaneous play; for SETTLE, the physics
// and the losing-control countdown are at rest, and no team has a weapon's
// effects still running (TeamBlock::busy, walking shots or detonators).
[[nodiscard]] bool simultaneous_settled(const MatchState& match);

// The simultaneous side state's part of the match checksum: the bytes of
// every field, only under the WORMHEAD logic version with active rules and
// a side state; 0 otherwise, so WA and default games keep their checksum.
[[nodiscard]] std::uint32_t simultaneous_checksum(const MatchState& match);

}  // namespace wh::sim
