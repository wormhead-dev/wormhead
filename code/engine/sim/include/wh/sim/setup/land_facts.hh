// SPDX-License-Identifier: GPL-3.0-or-later
// land.dat as the landscape's construction and the match's start
// read it: what the simulation takes from the map. The art is drawing and
// stays out.
#pragma once

#include <wh/sim/state/landscape.hh>

#include <cstdint>
#include <vector>

namespace wh::sim::setup {

struct LandFacts {
    struct SpawnPoint {
        std::int32_t x = 0;
        std::int32_t y = 0;

        friend bool operator==(SpawnPoint, SpawnPoint) = default;
    };

    std::int32_t width = 0;  // the art's: the clip and the map's width
    std::int32_t height = 0;
    std::uint32_t border = 0;
    std::uint32_t water_bottom_percent = 0;
    std::vector<SpawnPoint> spawn_points;    // at most 301
    CollisionMask collision;                 // before the rows under the water are cleared

    friend bool operator==(const LandFacts&, const LandFacts&) = default;
};

}  // namespace wh::sim::setup
