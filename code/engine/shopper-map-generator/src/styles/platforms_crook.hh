// SPDX-License-Identifier: GPL-3.0-or-later
// A crook: a thick walk with one or two bends that grows from a wall, the
// roof or the ground.
#pragma once

#include <drawing/canvas.hh>
#include <styles/platforms_land.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::shopper_map_generator {

class PlatformsCrook {
public:
    // Both outlive it.
    PlatformsCrook(math::RandomSource& random, PlatformsLand& land)
        : random_(random)
        , land_(land)
        , canvas_(land.canvas()) {}

    // Whether there was room for one.
    [[nodiscard]] bool add();

private:
    enum class Start : std::uint8_t {
        WALL,
        ROOF,
        GROUND
    };

    // One straight stretch.
    struct Leg {
        Box box;
        Point heading;
    };

    [[nodiscard]] std::optional<Point> start_from(Start start, std::int32_t thick, Point& heading);
    // As many legs as there is room for.
    [[nodiscard]] std::vector<Leg> lay_legs(Start start, std::int32_t thick, Point at, Point heading);
    // Small ledges on both sides of an upright leg.
    void add_grips(const Box& leg);

    math::RandomSource& random_;
    PlatformsLand& land_;
    Canvas& canvas_;
};

}  // namespace wh::shopper_map_generator
