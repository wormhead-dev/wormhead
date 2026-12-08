// SPDX-License-Identifier: GPL-3.0-or-later
// A gas cloud's stream state: the 0x38 bytes after its tag 25
// (the scatter effect's serializer; 0x34 below logic version 52). A walking shot
// gives one off every frame once its gas delay runs out; the cloud drifts
// with the wind, rises, swells, and poisons the worms near it every eleventh
// frame until it fades.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct GasCloudBlock {
    std::int32_t strength;    // the poison it gives (message POISONED's amount)
    math::Fixed x;
    math::Fixed y;
    math::Fixed speed_x;
    math::Fixed speed_y;
    std::int32_t age;         // 16.16; it is gone at 1.0
    std::int32_t ageing;      // added to its age every frame
    std::int32_t sprite;      // drawing
    std::int32_t smallest;    // its reach at birth, past 12 pixels
    std::int32_t largest;     // and at the end
    std::int32_t sprite_frame;  // drawing
    math::Fixed drag;         // kept of its speed every frame
    math::Fixed rise;         // added to its fall every frame
    std::int32_t team;        // whose poison it is (from logic version 52)

    friend bool operator==(const GasCloudBlock&, const GasCloudBlock&) = default;
};

static_assert(sizeof(GasCloudBlock) == 0x38);
static_assert(offsetof(GasCloudBlock, team) == 0x34);
static_assert(StreamBlock<GasCloudBlock>);

struct GasCloud {
    static constexpr KindTag KIND_TAG = KindTag::GAS_CLOUD;
    StreamKeys keys;
    GasCloudBlock block;
};

}  // namespace wh::sim
