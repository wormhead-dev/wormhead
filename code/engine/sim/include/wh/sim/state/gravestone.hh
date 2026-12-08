// SPDX-License-Identifier: GPL-3.0-or-later
// A gravestone's stream state: the entity base and the 0x20 bytes after its
// tag 21 (the object's serializer). A dying worm leaves one; it belongs
// to the worm's team.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstdint>

namespace wh::sim {

struct GravestoneBlock {
    std::uint32_t has_drowned;     // set the first time it is under water, never cleared
    std::int32_t handle_slot;      // its slot in the entity-handle registry
    std::uint32_t bubble_phase;    // +0x4000 a tick under water; a bubble each wrap
    std::uint32_t sprite_spin;     // +1310 a tick while it is on the map
    math::Fixed spawn_x;
    math::Fixed spawn_y;
    std::int32_t team;             // picks the team's gravestone sprite
    std::int32_t spin;             // its sign flips the sprite
};

static_assert(sizeof(GravestoneBlock) == 0x20);
static_assert(StreamBlock<GravestoneBlock>);

struct Gravestone {
    static constexpr KindTag KIND_TAG = KindTag::GRAVESTONE;
    StreamKeys keys;
    EntityBase entity;
    GravestoneBlock block;
};

}  // namespace wh::sim
