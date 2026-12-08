// SPDX-License-Identifier: GPL-3.0-or-later
// The world's stream state and its lists of entities.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/stage/slot_list.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// Written to the hashed record after the '!' marker.
struct WorldWater {
    std::int32_t water_level;     // a copy of the match's water level
    std::int32_t gravity;  // the scheme's value at SettingsBlock::gravity; the settle thresholds derive from it
    std::int32_t wind;
};

static_assert(sizeof(WorldWater) == 0xC);
static_assert(StreamBlock<WorldWater>);

// Written to the unhashed record: below these speeds an entity's
// speed is damped and then settled.
struct WorldSettling {
    math::Fixed damp_below;  // a hit zeroes a speed below this
    // (5 * gravity + 2) / 3 of the world's gravity, or the fixed threshold
    // in a version that does not settle by gravity.
    math::Fixed gravity_threshold;
    math::Fixed settle_below;  // a hit stops an entity whose |x| + |y| speed is below this
};

static_assert(sizeof(WorldSettling) == 0xC);
static_assert(StreamBlock<WorldSettling>);

inline constexpr std::size_t WORLD_LAYER_COUNT = 32;

struct World {
    WorldWater water{};
    WorldSettling settling;
    // The world's layer of all objects and Layers[32]: every entity, and the entities
    // by their layer. They order the physics, the collision tests and every
    // proximity scan, and each entity's index in both is in the stream.
    SlotList entities;
    std::array<SlotList, WORLD_LAYER_COUNT> layers;
};

}  // namespace wh::sim
