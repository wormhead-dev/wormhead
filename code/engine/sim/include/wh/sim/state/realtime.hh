// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's simultaneous turn window (docs/plans/realtime.md, Phase 1a):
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

namespace wh::sim {

struct MatchState;

// The teams WA's six team records hold.
inline constexpr std::size_t REALTIME_TEAM_SLOTS = 6;

// One team's turn state in a simultaneous window: what WA's single
// ManagerTurnBlock keeps for the one team whose turn it is, per team.
struct RealtimeTeamTurn {
    std::uint8_t worm_turn_ended = 0;  // the team's worm may act no more
    std::uint8_t shot_ended_turn = 0;  // the team's shot ended its turn
    std::uint8_t fired = 0;            // the team's worm fired
    std::uint8_t retreat_expired = 0;  // the team's retreat has run out
    std::uint8_t retreat_active = 0;   // the team's weapon put away starts a retreat
    std::uint8_t reserved_weapon = 0;  // the weapon whose shot took its ammo (0 for none)
    std::uint8_t worm = 0;             // the team's worm in the window (1..8)
    std::uint32_t retreat_time_ms = 0;
    std::uint32_t retreat_time_total_ms = 0;
    std::uint32_t damage_dealt = 0;  // this turn's damage, for the shot statistics
    std::uint32_t kills = 0;         // this turn's kills, for the shot statistics

    friend bool operator==(const RealtimeTeamTurn&, const RealtimeTeamTurn&) = default;
};

// A simultaneous turn window's teams, outside WA's stream. `playing` has a
// bit (team k as bit k - 1) for every team whose turn the window started and
// has not ended; `choosing_worm` has the same bits for teams that may still
// choose which of their worms takes the turn. `ending` is set once the
// window's time has run out and its retreats are playing out; `expired` is
// latched as soon as the time is up, while an action still finishes.
// `source_team` and `source_worm` are the damage resolution's shooter: the
// last valid shot's, or the attack message being delivered.
struct RealtimeState {
    std::uint8_t playing = 0;
    std::uint8_t choosing_worm = 0;
    std::uint8_t ending = 0;
    std::uint8_t expired = 0;
    std::uint8_t source_team = 0;
    std::uint8_t source_worm = 0;
    std::array<RealtimeTeamTurn, REALTIME_TEAM_SLOTS> teams{};

    friend bool operator==(const RealtimeState&, const RealtimeState&) = default;
};

// Turns the simultaneous side state on for `match`, resetting any earlier
// state. The first simultaneous window does this itself.
void enable_realtime(MatchState& match);

// Whether `match` plays by WORMHEAD's simultaneous turns with the SETTLE
// turn-end policy: the WORMHEAD logic version, active WORMHEAD rules, and
// that turn mode and policy. A WA match, a game without active rules and a
// sequential game all stay on WA's path.
[[nodiscard]] bool realtime_active(const MatchState& match);

// Whether a simultaneous turn window is under way: active, with at least one
// team whose turn has started and not ended.
[[nodiscard]] bool realtime_turn(const MatchState& match);

// Whether `team` has a turn in the current simultaneous window.
[[nodiscard]] bool realtime_plays(const MatchState& match, std::uint32_t team);

// Whether `team` may still choose its worm in the current window.
[[nodiscard]] bool may_choose_worm(const MatchState& match, std::uint32_t team);

// The simultaneous side state's part of the match checksum: the bytes of
// every field, only under the WORMHEAD logic version with active rules and
// a side state; 0 otherwise, so WA and default games keep their checksum.
[[nodiscard]] std::uint32_t realtime_checksum(const MatchState& match);

}  // namespace wh::sim
