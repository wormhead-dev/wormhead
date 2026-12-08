// SPDX-License-Identifier: GPL-3.0-or-later
// The moments worth watching again in a played match: what each was made of
// and its score. They come in four kinds, and each kind has its own scale: a
// score says which of two shots is the better, not whether a shot beats a
// rope run. find_moments finds them.
#pragma once

#include <wh/ids/weapon.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::highlights {

// A weapon use (a whole burst, for a gun) that hurt or killed enemies.
struct Shot {
    ids::Weapon weapon = ids::Weapon::NONE;
    bool from_rope = false;
    bool in_air = false;
    std::int32_t damage = 0;        // to enemies
    std::int32_t enemies_hurt = 0;
    std::int32_t kills = 0;
    std::int32_t drowned = 0;  // of the kills
    bool chain = false;        // three kills or more, the last of them long after the shot
    double distance = 0.0;     // the farthest of its projectiles flew, in pixels
    std::int32_t bounces = 0;  // that projectile's
    std::size_t flight_steps = 0;

    friend bool operator==(const Shot&, const Shot&) = default;
};

// A team's turn with two kills or more.
struct TurnKills {
    std::int32_t kills = 0;
    std::int32_t drowned = 0;
    std::vector<ids::Weapon> weapons;  // in the order they were first used

    friend bool operator==(const TurnKills&, const TurnKills&) = default;
};

// A rope run long enough to be a stunt, or one that ended in a shot from the
// rope that hurt or killed; and what the worm fired from the rope during it.
struct RopeStunt {
    std::int32_t attachments = 0;
    double path = 0.0;       // pixels travelled
    double top_speed = 0.0;  // pixels a step
    std::vector<ids::Weapon> fired;
    std::int32_t fired_damage = 0;
    std::int32_t fired_kills = 0;

    friend bool operator==(const RopeStunt&, const RopeStunt&) = default;
};

// A stretch of seconds in which a lot happened at once: explosions, damage
// or deaths, not only things moving.
struct BusyStretch {
    std::int32_t explosions = 0;
    std::int32_t damage = 0;
    std::int32_t deaths = 0;
    std::int32_t most_moving = 0;
    std::int32_t most_projectiles = 0;
    std::int32_t most_worms_moving = 0;

    friend bool operator==(const BusyStretch&, const BusyStretch&) = default;
};

template <class What>
struct Moment {
    std::size_t from = 0;  // the steps it spans
    std::size_t to = 0;
    std::size_t turn = 0;   // from 1; 0 before the first turn
    std::int32_t team = 0;  // whose moment it is, 0 for nobody's
    std::int32_t worm = 0;  // 0 when it is no one worm's
    double score = 0.0;     // against others of its kind
    What what;

    friend bool operator==(const Moment&, const Moment&) = default;
};

// A match's moments, each kind best first.
struct Moments {
    std::vector<Moment<Shot>> shots;
    std::vector<Moment<TurnKills>> turns;
    std::vector<Moment<RopeStunt>> rope_stunts;
    std::vector<Moment<BusyStretch>> busy_stretches;

    friend bool operator==(const Moments&, const Moments&) = default;
};

}  // namespace wh::highlights
