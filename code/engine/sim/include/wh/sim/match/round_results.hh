// SPDX-License-Identifier: GPL-3.0-or-later
// What the engine leaves the front end once a round is over: the results
// the match loop fills from the frame's snapshot and the match's statistics.
// The front end decides from it whether the match goes on
// (wh::sim::setup::count_round) and carries the alliances' weapons into the
// next round (next_round_request). Left out: the console's counters, which
// only typed chat lines add to, and the options written back into the
// settings past the block (the scroll speed and the weapon panel's size),
// which the front end saves to the registry.
#pragma once

#include <wh/sim/messages/player_command.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::sim {

// A worm's line of the results (0x70 bytes, in the results' order), copied
// from its record (state/match_data.hh's WormRecord).
struct WormResults {
    std::uint32_t pending_damage = 0;
    std::uint32_t starting_health = 0;
    std::int32_t health = 0;
    std::uint32_t damage_received = 0;
    std::uint32_t kills = 0;
    std::uint32_t damage_to_enemies = 0;
    std::uint32_t allies_killed = 0;
    std::uint32_t damage_to_allies = 0;
    std::int32_t teleports = 0;
    std::int32_t turn_seconds = 0;
    std::int32_t alive_until_second = 0;
    std::int32_t most_kills_in_a_turn = 0;
    std::int32_t most_damage_in_a_turn = 0;
    std::int32_t pickups_kind_1 = 0;
    std::int32_t pickups_kind_4 = 0;
    std::int32_t pickups_kind_2 = 0;
    std::int32_t pickups_kind_5 = 0;
    std::int32_t highest_flight = 0;
    std::int32_t widest_flight = 0;
    std::uint32_t home_runs = 0;
    std::uint32_t turns_played = 0;
    std::array<std::uint32_t, 5> use_counts{};
    std::uint32_t shots_fired = 0;
    std::uint32_t shots_missed = 0;

    friend bool operator==(const WormResults&, const WormResults&) = default;
};

struct TeamResults {
    std::vector<WormResults> worms;  // its worm count's
    std::uint32_t eliminated = 0;
    std::int32_t panel_figure = 0;  // the value the panel's animated figure shows

    friend bool operator==(const TeamResults&, const TeamResults&) = default;
};

inline constexpr std::size_t WEAPON_KINDS = 71;

struct RoundResults {
    // The engine's end state, or the game state when the engine's is
    // ROUND_OVER and the game's is set.
    EndState end_state = EndState::PLAYING;
    std::uint32_t match_time_ms = 0;
    std::uint32_t turn_time_ms = 0;
    // The team at the top of the standings once the round ended (the round query's
    // word 9), from 1; 0 for empty standings. The front end takes it for the
    // round's winner.
    std::int32_t top_team = 0;
    // And the setup's snapshot rule and layout.
    std::uint8_t snapshot_rule = 0;
    std::uint8_t snapshot_layout = 0;
    std::vector<TeamResults> teams;  // the match's teams, from team 1
    // Per alliance group, its weapons' ammunition as it stands: the low 16
    // bits of each count.
    std::vector<std::array<std::int16_t, WEAPON_KINDS>> alliance_ammo;
    // The players, each still counted in: with no network (no event sink)
    // every one is, as nothing but the reset writes the flags read.
    std::int32_t players = 0;

    friend bool operator==(const RoundResults&, const RoundResults&) = default;
};

// The manager's round query as the engine reads it (the manager's query, its
// words 1 to 3): whether the manager has seen the round over and announced
// its end, whether the round is decided as it stands, and whether
// sudden death has begun or is counted down to.
// the round's end begins the round's end on the first; the Escape menu
// opens on neither of the first two and offers no forced sudden death on
// the third.
struct RoundEndQuery {
    bool seen_over = false;
    bool decided = false;
    bool sudden_death = false;

    friend bool operator==(const RoundEndQuery&, const RoundEndQuery&) = default;
};

[[nodiscard]] RoundEndQuery round_end_query(const MatchState& match);

// The capture once the engine stopped with `end_state` as its end state.
[[nodiscard]] RoundResults round_results(const MatchState& match, EndState end_state);

}  // namespace wh::sim
