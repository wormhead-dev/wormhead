// SPDX-License-Identifier: GPL-3.0-or-later
// The world's lists of entities (the world's layers), named by what is in
// them. An entity is in one (EntityBlock::layer); its collision tests look in
// the lists its mask names (EntityBlock::collides_with, a bit per layer).
#pragma once

#include <cstdint>
#include <utility>

namespace wh::sim {

enum class Layer : std::uint32_t {
    NONE = 0,
    LANDSCAPE = 1,
    STANDING_WORMS = 2,  // at rest, walking or taking aim
    MOVING_WORMS = 3,    // falling, flung or with the weapon out
    JUMPING_WORMS = 4,   // jumping or on the jet pack
    SWINGING_WORMS = 5,  // knocked, on the ninja rope or the bungee
    FLOATING_WORMS = 6,  // swimming at rest
    SWIMMING_WORMS = 7,  // swimming and moving
    TIMED_CHARGES = 9,
    MINES = 10,
    CRATES = 11,
    UNKNOWN_12 = 12,   // sinks through everything once drowned (from logic version 35)
    GRAVESTONES = 13,
    PROJECTILES = 15,
    ARROWS = 16,
    OIL_DRUMS = 17,
    WATER = 22,  // no entity's list: a mask's bit for floating on the water
};

// The layer's bit in a collision mask.
[[nodiscard]] constexpr std::uint32_t layer_bit(Layer layer) { return 1u << std::to_underlying(layer); }

// The worms' layers, from standing to swimming.
[[nodiscard]] constexpr bool worm_layer(Layer layer) {
    return layer >= Layer::STANDING_WORMS && layer <= Layer::SWIMMING_WORMS;
}

}  // namespace wh::sim
