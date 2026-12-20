// SPDX-License-Identifier: GPL-3.0-or-later
// Realtime play (docs/plans/realtime.md): every team still in play takes its
// turn at the same time. It is a WORMHEAD rule: only a match under the
// WORMHEAD logic version with a realtime rule has it, and only wormhead's own
// match setup turns it on (enable_realtime), so no WA match and no recording
// ever does. Its state is kept outside WA's stream image; the match's
// checksum adds it (realtime_checksum) under the WORMHEAD logic version only.
//
// The manager keeps one team's turn as WA does, the holder's: it owns the
// wind, the turn's clock and the turn's end. When the holder's turn starts,
// every other team in play gets its next worm and its turn's start as the
// holder does; when the holder's turn ends, theirs end with it. A team takes only its own key commands
// (their first word is the team), so every team's worm moves on its own keys
// in the same frame. The placing of worms stays one team at a time.
//
// What a team's own worms do draws from the team's own generator (its voices,
// its idle animations, its rope's twang, the wind's push on it, its drill), so
// one team's moves never shift another team's draws: a team's worm moves the
// same whatever the others do. The match's own events (the wind, crates, the
// clock) keep the match's generator. Nothing the display's pace drives
// changes the match either, as every machine's match must step alike: a worm
// idle with its turn calls out on its frame, not on the display's tick.
//
// The race mode: no clock runs (the turn's and the round's time stand still),
// nothing ends the turn (the turn's time, a worm losing control or hurt, a
// used weapon, the end-turn key), and a used weapon starts no retreat. With a
// finish, the first team whose living worm stands in it wins: every other team
// is out at once (as a surrender leaves it), so WA's own round's end finds one
// alliance standing. Teams that reach it on the same frame are taken in team
// order. Each team's finishing frame is kept for the results.
//
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

struct MatchState;

enum class RealtimeMode : std::uint8_t {
    RACE,           // every team moves at once, with no clock and no turn's end
};

// A race's finish: a rectangle of the map, in pixels, its left and top
// inside, its right and bottom outside.
struct FinishZone {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;

    friend bool operator==(const FinishZone&, const FinishZone&) = default;
};

// Whether the pixel (x, y) lies in the zone.
[[nodiscard]] constexpr bool contains(const FinishZone& zone, std::int32_t x, std::int32_t y) {
    return x >= zone.left && x < zone.right && y >= zone.top && y < zone.bottom;
}

// The realtime rule's options.
struct RealtimeRule {
    RealtimeMode mode = RealtimeMode::RACE;
    std::optional<FinishZone> finish{};

    friend bool operator==(const RealtimeRule&, const RealtimeRule&) = default;
};

inline constexpr std::size_t REALTIME_TEAM_SLOTS = 6;

// The rule, the teams beside the holder, their generators,
// their first finishing frames (plus one), and the winner.
struct RealtimeState {
    RealtimeRule rule;
    std::uint8_t playing = 0;
    std::uint8_t choosing_worm = 0;  // eligible teams beside the holder, with the same bits as playing
    std::array<std::uint32_t, REALTIME_TEAM_SLOTS> team_random{};
    std::array<std::uint32_t, REALTIME_TEAM_SLOTS> finished{};
    std::uint32_t winner = 0;
    friend bool operator==(const RealtimeState&, const RealtimeState&) = default;
};

// Turns realtime on for a match wormhead's own setup has set up at a WA
// logic version: the match moves to the WORMHEAD logic version, every team
// plays from the next turn's start, and each team's generator is seeded from
// the match's and the team's number.
void enable_realtime(MatchState& match, const RealtimeRule& rule);

// Whether team `team` takes its turn now: the manager's turn is its own, or
// the rule started it beside the holder's. Under no rule, only the holder.
[[nodiscard]] bool realtime_plays(const MatchState& match, std::uint32_t team);

// Whether the rule has started teams' turns beside the holder's: while it
// has, every team in play takes its keys in each step, from whichever
// machine its player is on.
[[nodiscard]] bool realtime_turn(const MatchState& match);

// Whether a team's worm may still be chosen. The holder uses the WA frame's
// flag; in simultaneous play each other team keeps its own.
[[nodiscard]] bool may_choose_worm(const MatchState& match, std::uint32_t team);

// The players whose teams the rule has in play now, as bits (player k as
// bit k, for the players below 32); none while it has started no team
// beside the holder's.
[[nodiscard]] std::uint32_t realtime_players(const MatchState& match);

// The rule's part of the match's checksum (match_checksum.h): the hash of
// the teams it started, their worm choice and generators, and the
// finish and who reached it when; 0 without the rule.
[[nodiscard]] std::uint32_t realtime_checksum(const MatchState& match);

}  // namespace wh::sim
