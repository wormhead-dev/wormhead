// SPDX-License-Identifier: GPL-3.0-or-later
// The gate between the turns of WORMHEAD's online simultaneous match with
// Immediate turn end. There the players record each turn apart and then watch
// all of the recordings played together, so a turn may not start by itself:
// once the last turn is over the match waits here, just before the next turn's
// start, until command OPEN_ROUND opens it. The gate is part of the match's
// checksum and its saved state; no other match has one. A recording of such a
// match has the gate too, and its own OPEN_ROUND commands open it.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/command.hh>
#include <wh/sim/state/simultaneous_turns.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

struct MatchState;
struct Settings;

enum class RoundGatePhase : std::uint8_t {
    PASSED,   // a turn is on, or its end is being played out
    WAITING,  // the next turn waits for command OPEN_ROUND
    OPENING,  // the command has come; the turn starts at the end of the step
};

using WeaponCounts = std::array<std::int32_t, ids::WEAPON_COUNT>;

struct RoundShower {
    bool started = false;
    std::uint32_t left = 0;
    std::int32_t timer_ms = 0;

    friend bool operator==(const RoundShower&, const RoundShower&) = default;
};

struct RoundGate {
    RoundGatePhase phase = RoundGatePhase::PASSED;
    std::uint8_t teams = 0;         // the teams the command keeps in the turn (team k as bit k - 1)
    std::uint8_t placing_team = 0;  // the team whose turn places a worm; 0 when every team plays
    std::uint32_t frames = 0;       // since the round opened

    // Shares last until the last turn ends, even for a team that has left.
    std::array<std::optional<WeaponCounts>, SIMULTANEOUS_TEAM_SLOTS> shares{};
    std::array<RoundShower, SIMULTANEOUS_TEAM_SLOTS> showers{};

    friend bool operator==(const RoundGate&, const RoundGate&) = default;
};

// Every team, for OPEN_ROUND.
inline constexpr std::uint8_t ALL_ROUND_TEAMS = 0x3F;

// The team's share during an allied turn, otherwise the alliance's stock.
[[nodiscard]] const WeaponCounts& weapon_counts(const MatchState& match, std::uint32_t team);

// All an alliance holds: its stock and, during an allied turn, its teams'
// shares with it. An endless supply anywhere is endless here.
[[nodiscard]] WeaponCounts alliance_stock(const MatchState& match, std::size_t alliance);

// Whether `match` waits at a gate between its turns.
[[nodiscard]] bool rounds_gated(const MatchState& match);

// Whether `match` waits at its gate now.
[[nodiscard]] bool round_waiting(const MatchState& match);

// Command OPEN_ROUND: the next turn starts. Every team in play starts it, so
// that the wind and the worms are the same whichever teams go on; the teams
// not in `teams` end theirs at once, with nothing said about it.
[[nodiscard]] Command open_round(std::uint8_t teams);

// Command TURN_TIME_UP: `team`'s time has run out, though its clock has not:
// its player's recording is over. What the worm is doing is finished first,
// and the scheme's retreat follows, as when the clock itself runs out.
[[nodiscard]] Command turn_time_up(std::int32_t team);

// Whether `team` can still play a turn: it has not lost or surrendered, some
// worm of it is alive, and it is no spectator.
[[nodiscard]] bool team_in_play(const MatchState& match, std::uint32_t team);

// The team `player` plays in the next round, or in the one under way: the
// first of the player's teams in play, or nothing (0). A round that places a
// worm belongs to the placing team alone.
[[nodiscard]] std::uint32_t round_team(const MatchState& match, std::int32_t player);

// What `team` has left of its turn, or of its retreat once that has begun, in
// ms; none while it has no turn, or while neither clock runs: a shot is in the
// air, or the retreat is over.
[[nodiscard]] std::optional<std::int32_t> round_time_left_ms(const MatchState& match, std::uint32_t team);

// The most frames a player's part in one of the match's rounds may take: the
// hot seat delay and the turn's time, with room for what lengthens a turn (time
// crates, Double Time, a shot in progress as the time runs out) and the
// retreat. Placing a worm by hand always fits, and a turn without end has a
// limit of its own.
[[nodiscard]] std::uint32_t round_most_frames(const Settings& settings);

// How long a round's turns may last while they are played out: as long as the
// longest recording, and then what a worm or its shot may still take to come to
// its end. A turn that isn't over by then ends, whatever its worm is doing, so
// that no round goes on for ever. The match itself keeps the time, so it ends
// at the same step for every player.
[[nodiscard]] std::uint32_t round_longest_frames(const Settings& settings);

}  // namespace wh::sim
