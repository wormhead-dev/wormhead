// SPDX-License-Identifier: GPL-3.0-or-later
// wh::ids::VersionMode -- what a logic version changes in a match's rules on
// top of its scheme. Most versions change nothing. The RubberWorm versions
// sit in runs beside the releases, one mode each. wh-sim applies the modes,
// wh-assets applies them to a RubberWorm scheme's version override, and
// wh-protocol starts a match on the newest plain version the players share.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::ids {

enum class VersionMode : std::uint8_t {
    // The scheme plays as it is.
    PLAIN,
    // Changes nothing, but is not a plain version: a host never starts on it.
    UNCHANGED,
    // Batty rope 1 or 2.
    BATTY_ROPE_1,
    BATTY_ROPE_2,
    // The rope pushes worms all the way, and batty rope 3 or 5 to 9.
    ROPE_PUSH_BATTY_ROPE_3,
    ROPE_PUSH_BATTY_ROPE_5,
    ROPE_PUSH_BATTY_ROPE_6,
    ROPE_PUSH_BATTY_ROPE_7,
    ROPE_PUSH_BATTY_ROPE_8,
    ROPE_PUSH_BATTY_ROPE_9,
    // RubberWorm's rules: each mode below adds to the one before it.
    RUBBERWORM,
    // Batty rope 5, more super weapons and the impact effect.
    RUBBERWORM_BATTY_ROPE,
    // Lower speed caps for worms and ropes.
    RUBBERWORM_SLOWER,
    // Higher speed caps, circular aim and anti-lock power.
    RUBBERWORM_FASTER,
    // The worms' cap lowered again, the rope's kept.
    RUBBERWORM_FASTER_ROPE,
    // With the girder's radius assist and batty rope 6 to 9.
    RUBBERWORM_FASTER_ROPE_6,
    RUBBERWORM_FASTER_ROPE_7,
    RUBBERWORM_FASTER_ROPE_8,
    RUBBERWORM_FASTER_ROPE_9,
    // The game runs at one and a half times its speed.
    ONE_AND_A_HALF_SPEED,
    // Worms pass through other worms: phasing 2 or 1 for every worm, or
    // phasing 3 for enemies only.
    PHASING_2,
    PHASING_1,
    ENEMY_PHASING_3,
};

// The batty rope a mode sets, 0 for a mode that sets none.
[[nodiscard]] constexpr std::uint8_t batty_rope(VersionMode mode) {
    switch (mode) {
    case VersionMode::BATTY_ROPE_1:
        return 1;
    case VersionMode::BATTY_ROPE_2:
        return 2;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_3:
        return 3;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_5:
    case VersionMode::RUBBERWORM_BATTY_ROPE:
    case VersionMode::RUBBERWORM_SLOWER:
    case VersionMode::RUBBERWORM_FASTER:
    case VersionMode::RUBBERWORM_FASTER_ROPE:
        return 5;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_6:
    case VersionMode::RUBBERWORM_FASTER_ROPE_6:
        return 6;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_7:
    case VersionMode::RUBBERWORM_FASTER_ROPE_7:
        return 7;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_8:
    case VersionMode::RUBBERWORM_FASTER_ROPE_8:
        return 8;
    case VersionMode::ROPE_PUSH_BATTY_ROPE_9:
    case VersionMode::RUBBERWORM_FASTER_ROPE_9:
        return 9;
    default:
        return 0;
    }
}

namespace version_modes {

inline constexpr std::int32_t LAST_VERSION = 500;

// Versions apart from one run to the next in a stretch of releases.
inline constexpr std::int32_t RELEASE_STEP = 7;

using enum VersionMode;

// Versions from `first`, one mode each until the first PLAIN; `times` runs,
// RELEASE_STEP versions apart.
struct Run {
    std::int32_t first = 0;
    std::array<VersionMode, 5> modes{};
    std::int32_t times = 1;
};

// The runs beside a release from 3.6.29 on: the rope pushes, the speed, the
// release's RubberWorm rules and the phasing.
inline constexpr std::array<VersionMode, 5> PUSH_8_GROUP{ROPE_PUSH_BATTY_ROPE_8, ONE_AND_A_HALF_SPEED,
                                                         RUBBERWORM_FASTER_ROPE_8, PHASING_1, ENEMY_PHASING_3};
inline constexpr std::array<VersionMode, 5> PUSH_9_GROUP{ROPE_PUSH_BATTY_ROPE_9, ONE_AND_A_HALF_SPEED,
                                                         RUBBERWORM_FASTER_ROPE_9, PHASING_1, ENEMY_PHASING_3};

inline constexpr std::array<Run, 26> RUNS{{
    {.first = 11, .modes = {BATTY_ROPE_1, BATTY_ROPE_2, UNCHANGED}},
    {.first = 15, .modes = {ROPE_PUSH_BATTY_ROPE_3}},
    {.first = 19, .modes = {UNCHANGED}},
    {.first = 25, .modes = {ONE_AND_A_HALF_SPEED}},
    {.first = 27, .modes = {ONE_AND_A_HALF_SPEED}},
    {.first = 36, .modes = {ROPE_PUSH_BATTY_ROPE_5}},
    {.first = 39, .modes = {RUBBERWORM, RUBBERWORM_BATTY_ROPE}},
    {.first = 46, .modes = {RUBBERWORM_SLOWER}},
    {.first = 63, .modes = {ROPE_PUSH_BATTY_ROPE_5, ONE_AND_A_HALF_SPEED, RUBBERWORM_SLOWER}},
    {.first = 69, .modes = {RUBBERWORM_FASTER}},
    {.first = 73, .modes = {ROPE_PUSH_BATTY_ROPE_5, ONE_AND_A_HALF_SPEED, RUBBERWORM_FASTER_ROPE}},
    {.first = 86, .modes = {ROPE_PUSH_BATTY_ROPE_6, ONE_AND_A_HALF_SPEED, RUBBERWORM_FASTER_ROPE_6}},
    {.first = 91, .modes = {UNCHANGED}},
    {.first = 96, .modes = {ROPE_PUSH_BATTY_ROPE_6, ONE_AND_A_HALF_SPEED, RUBBERWORM_FASTER_ROPE_6, PHASING_2}},
    {.first = 102, .modes = {ROPE_PUSH_BATTY_ROPE_6, ONE_AND_A_HALF_SPEED, RUBBERWORM_FASTER_ROPE_6, PHASING_1}},
    {.first = 108,
     .modes = {ROPE_PUSH_BATTY_ROPE_7, ONE_AND_A_HALF_SPEED, RUBBERWORM_FASTER_ROPE_7, PHASING_1, ENEMY_PHASING_3},
     .times = 3},
    {.first = 138, .modes = PUSH_8_GROUP, .times = 2},
    {.first = 154, .modes = PUSH_8_GROUP},
    {.first = 162, .modes = PUSH_8_GROUP},
    {.first = 183, .modes = PUSH_8_GROUP, .times = 7},
    {.first = 232, .modes = PUSH_9_GROUP, .times = 36},
}};

[[nodiscard]] consteval std::array<VersionMode, LAST_VERSION + 1> build() {
    std::array<VersionMode, LAST_VERSION + 1> table{};
    for (const Run& run : RUNS) {
        for (std::int32_t time = 0; time < run.times; ++time) {
            const std::int32_t start = run.first + (time * RELEASE_STEP);
            auto version = static_cast<std::size_t>(start);
            for (const VersionMode mode : run.modes) {
                if (mode == PLAIN) {
                    break;
                }

                table.at(version++) = mode;
            }
        }
    }

    return table;
}

inline constexpr std::array<VersionMode, LAST_VERSION + 1> TABLE = build();

}  // namespace version_modes

// The mode of a logic version; PLAIN outside 0 to 500.
[[nodiscard]] constexpr VersionMode version_mode(std::int32_t version) {
    if (version < 0 || version > version_modes::LAST_VERSION) {
        return VersionMode::PLAIN;
    }

    return version_modes::TABLE[static_cast<std::size_t>(version)];
}

}  // namespace wh::ids
