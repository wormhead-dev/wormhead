// SPDX-License-Identifier: GPL-3.0-or-later
// The landscape entity's stream state: the entity base and the 0x10 bytes
// after its tag 28. Its debris particles and sky bands are drawing state
// and are not written.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstdint>

namespace wh::sim {

struct LandscapeBlock {
    std::uint32_t map_width;    // a copy of the match's map width
    std::uint32_t map_height;   // a copy of the spawn area's height
    math::Fixed wind;           // eased toward target_wind by 327 per frame
    math::Fixed target_wind;    // message SET_WIND_TARGET's first word
};

static_assert(sizeof(LandscapeBlock) == 0x10);
static_assert(StreamBlock<LandscapeBlock>);

// The landscape entity (tag 28, registry key (0, 1)).
struct LandscapeEntity {
    static constexpr KindTag KIND_TAG = KindTag::LANDSCAPE_ENTITY;
    StreamKeys keys;
    EntityBase entity;
    LandscapeBlock block;
};

}  // namespace wh::sim
