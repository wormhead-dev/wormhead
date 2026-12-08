// SPDX-License-Identifier: GPL-3.0-or-later
// What happened in a played match, as the highlights see it: every weapon
// use with the state of the worm that used it, every hit, death and
// drowning, every projectile's flight, every rope run and how busy each
// second was. A Recorder collects them while the match plays; find_moments
// scores them. Teams count from 1 and worms from 1 within their team, as the
// match's own records do; a step is one engine frame (50 a second).
#pragma once

#include <wh/ids/weapon.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace wh::highlights {

inline constexpr std::size_t STEPS_PER_SECOND = 50;
inline constexpr std::size_t MAX_TEAMS = 6;

// A weapon (or a utility) put to use: the match's WeaponUsed. A burst (a
// gun's bullets, a flame thrower's stream) is one use, from its first shot.
struct WeaponUse {
    std::size_t step = 0;
    std::size_t last = 0;  // the step of its burst's last shot; its own for a single shot
    std::int32_t team = 0;
    std::int32_t worm = 0;
    ids::Weapon weapon = ids::Weapon::NONE;
    // Steps since the worm last hung on a rope, and since it was last off
    // the ground (the rope included); nothing when it never was.
    std::optional<std::size_t> since_rope;
    std::optional<std::size_t> since_air;

    friend bool operator==(const WeaponUse&, const WeaponUse&) = default;
};

// Health a worm lost: the match's HealthLost.
struct Hit {
    std::size_t step = 0;
    std::int32_t team = 0;
    std::int32_t worm = 0;
    std::int32_t amount = 0;
    // A loss that can kill. Not the news that a worm was poisoned (it takes
    // no health yet) and not a kamikaze's own.
    bool counts = false;
    // Lost once the turn was over and nobody was shooting any more: poison's
    // toll, sudden death's.
    bool after_turn = false;

    friend bool operator==(const Hit&, const Hit&) = default;
};

// A worm whose health reached 0 or that went into the water, with the
// killer its record names (team 0: nobody).
struct Death {
    std::size_t step = 0;
    std::int32_t team = 0;
    std::int32_t worm = 0;
    std::int32_t killer_team = 0;
    std::int32_t killer_worm = 0;
    bool drowned = false;

    friend bool operator==(const Death&, const Death&) = default;
};

// A worm that started drowning.
struct Drowning {
    std::size_t step = 0;
    std::int32_t team = 0;
    std::int32_t worm = 0;

    friend bool operator==(const Drowning&, const Drowning&) = default;
};

// One projectile from the step it appeared until the step it was last seen,
// in pixels.
struct Flight {
    std::size_t first = 0;
    std::size_t last = 0;
    std::int32_t team = 0;  // the team and worm that launched it, 0 for none
    std::int32_t worm = 0;
    double start_x = 0.0;
    double start_y = 0.0;
    double end_x = 0.0;
    double end_y = 0.0;
    std::int32_t bounces = 0;

    friend bool operator==(const Flight&, const Flight&) = default;
};

// One worm's time on the ninja rope in one turn: from its first rope shot
// (or the turn's start, for a worm still hanging from its turn before) until
// it is back on the ground, long off the rope, or its turn ends; re-ropes
// included.
struct RopeRun {
    std::size_t start = 0;
    std::size_t end = 0;
    std::int32_t team = 0;
    std::int32_t worm = 0;
    std::int32_t attachments = 0;  // times it took hold of a rope
    std::size_t rope_steps = 0;    // steps hanging on the rope
    double path = 0.0;             // pixels travelled
    double top_speed = 0.0;        // pixels a step

    friend bool operator==(const RopeRun&, const RopeRun&) = default;
};

// How busy one second of the match was.
struct Second {
    std::int32_t explosions = 0;
    std::int32_t damage = 0;  // of the hits that count, in a turn
    std::int32_t deaths = 0;
    std::int32_t most_moving = 0;       // the most things moving in one step
    std::int32_t most_projectiles = 0;  // the most projectiles in the air in one step
    std::int32_t most_worms_moving = 0;
    std::int32_t most_fires = 0;

    friend bool operator==(const Second&, const Second&) = default;
};

// A team's turn began.
struct TurnStart {
    std::size_t step = 0;
    std::int32_t team = 0;

    friend bool operator==(const TurnStart&, const TurnStart&) = default;
};

struct Facts {
    std::size_t steps = 0;
    std::int32_t team_count = 0;
    std::array<std::int32_t, MAX_TEAMS> alliances{};  // by team - 1
    std::vector<WeaponUse> uses;
    std::vector<Hit> hits;
    std::vector<Death> deaths;
    std::vector<Drowning> drownings;
    std::vector<Flight> flights;
    std::vector<RopeRun> rope_runs;
    std::vector<Second> seconds;
    std::vector<TurnStart> turns;

    friend bool operator==(const Facts&, const Facts&) = default;
};

}  // namespace wh::highlights
