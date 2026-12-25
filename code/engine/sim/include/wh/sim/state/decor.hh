// SPDX-License-Identifier: GPL-3.0-or-later
// A landscape decor sprite's stream state.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// Written after class tag 23: a sprite drifting in the background
// with the wind.
struct DecorBlock {
    math::Fixed depth;          // the draw order, 25.0 down by 1 per sprite
    std::int32_t frame = 0;         // the animation frame, advanced by frame_step
    std::int32_t frame_step = 0;
    std::int32_t sprite = 0;
    math::Fixed x;              // wraps 128 px outside the map's sides
    math::Fixed y;              // never changes
    math::Fixed drift;          // added to x every frame with 10 * wind
    math::Fixed wind;           // eased toward target_wind by 327 a frame
    math::Fixed target_wind;    // message SET_WIND_TARGET's first word
};

static_assert(sizeof(DecorBlock) == 0x24);
static_assert(StreamBlock<DecorBlock>);

struct Decor {
    static constexpr KindTag KIND_TAG = KindTag::DECOR;
    StreamKeys keys;
    DecorBlock block;
};

}  // namespace wh::sim
