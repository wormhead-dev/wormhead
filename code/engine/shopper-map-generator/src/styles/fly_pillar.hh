// SPDX-License-Identifier: GPL-3.0-or-later
// The tall thing in the middle of a Fly map, which players must fly over. It
// always has two equal sides.
#pragma once

#include <drawing/canvas.hh>
#include <drawing/mask.hh>
#include <drawing/openings.hh>

#include <wh/math/random_source.hh>

#include <cstdint>

namespace wh::shopper_map_generator {

inline constexpr std::int32_t MIDDLE = MAP_WIDTH / 2;

enum class FlyPillar : std::uint8_t {
    SKYSCRAPER,
    PLATES,
    MACHINE,
    GOBLET,
    ROCKET,
    SPIRE,
    TOTEM,
    TWINS,
    ROBOT,
};

// A map with nothing but the pillar on it, from its top down to the floor.
[[nodiscard]] Mask draw_fly_pillar(math::RandomSource& random, FlyPillar pillar, Stretch height);

}  // namespace wh::shopper_map_generator
