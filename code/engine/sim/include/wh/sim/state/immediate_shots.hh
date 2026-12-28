// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sim/stage/object_id.hh>

#include <cstdint>
#include <vector>

namespace wh::sim {

// An Immediate turn can end with attacks still in play. Keep each shot with
// its originating worm's turn. The objects include weapons that can still hit
// and victims that can still take damage from the resulting knockback.
struct ImmediateShot {
    std::uint32_t id = 0;
    bool hit = false;
    std::vector<ObjectId> objects;
    friend bool operator==(const ImmediateShot&, const ImmediateShot&) = default;
};

struct ImmediateShotTurn {
    std::uint32_t team = 0;
    std::uint32_t worm = 0;
    bool closed = false;
    std::uint32_t damage = 0;
    std::uint32_t kills = 0;
    std::vector<ImmediateShot> shots;
    friend bool operator==(const ImmediateShotTurn&, const ImmediateShotTurn&) = default;
};

struct ImmediateShots {
    std::uint32_t next_id = 1;
    std::uint32_t rain_shot = 0;
    std::vector<ImmediateShotTurn> turns;
    friend bool operator==(const ImmediateShots&, const ImmediateShots&) = default;
};

}  // namespace wh::sim
