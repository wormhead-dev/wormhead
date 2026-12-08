// SPDX-License-Identifier: GPL-3.0-or-later
// How an object names itself in the sync stream.
#pragma once

#include <cstdint>

namespace wh::sim {

// What an object is to the objects that look it up by its registry
// keys: the second key. The first is its number among its kind.
enum class RegistryKind : std::int32_t {
    LANDSCAPE = 1,   // (0, 1)
    WORM = 2,        // (16 * team + worm, 2)
    MANAGER = 20,    // (0, 20)
    TEAM = 21,       // (team, 21)
    FIRES = 23,      // (0, 23): what the fires burn under
    LAUNCHER = 25,   // (0, 25): what the projectiles are fired under
    PARTICLES = 26,  // (0, 26): the particle pool
};

// The registry keys an object's stream header carries, as the low bytes
// the game writes.
struct StreamKeys {
    std::uint8_t first = 0;
    std::uint8_t second = 0;

    friend constexpr bool operator==(StreamKeys, StreamKeys) = default;
};

}  // namespace wh::sim
