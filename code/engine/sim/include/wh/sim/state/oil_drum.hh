// SPDX-License-Identifier: GPL-3.0-or-later
// An oil drum's stream state: the entity base and the 0x18 bytes after its
// tag 30 (the object's serializer; 0x14 below logic version 41). Drums
// are placed at the start; an explosion or enough pushes set one off, and
// it bursts into fire.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstdint>

namespace wh::sim {

struct OilDrumBlock {
    std::int32_t sunk;              // set once it is under water; then nothing sets it off
    std::int32_t handle_slot;       // its slot in the entity-handle registry
    std::int32_t push_damage;       // the damage of the close-combat pushes it took
    std::int32_t push_damage_limit; // 50; reaching it sets the drum off
    std::uint32_t bubble_phase;     // +0x4000 a frame under water; a bubble each wrap
    std::int32_t set_off_by;        // the team whose explosion or push set it off
};

static_assert(sizeof(OilDrumBlock) == 0x18);
static_assert(StreamBlock<OilDrumBlock>);

struct OilDrum {
    static constexpr KindTag KIND_TAG = KindTag::OIL_DRUM;
    StreamKeys keys;
    EntityBase entity;
    OilDrumBlock block;
};

}  // namespace wh::sim
