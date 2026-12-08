// SPDX-License-Identifier: GPL-3.0-or-later
// A Longbow arrow's stream state: the entity base and the 0x4C bytes after
// its tag 12 (the object's serializer). The Longbow shoots one at a fixed
// speed; it flies without wind or gravity, pushes what it hits, and one that
// sticks in the landscape becomes landscape.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct ArrowBlock {
    std::int32_t handle_slot;     // its slot in the entity-handle registry
    LaunchParams launch;          // the Longbow's launch; its team is whose arrow it is
    std::int32_t damage;          // from the Longbow's definition, its push's damage
    std::int32_t bubble_phase;    // +0x4000 a frame in the water; a bubble each wrap
    // Where it points, 0x10000 to a turn, kept to its low word; a 32nd
    // of a turn picks its collision shape (10 on) and its picture.
    std::int32_t heading;
    std::int32_t was_floating;    // it floated last frame (its splash is drawing)
    std::int32_t sunk;            // once drowned it collides with the water alone
    std::int32_t falling;         // off the map's sides, gravity pulls it twice as hard
    // It hit the landscape; the frame's landing pass lands its
    // picture there.
    std::int32_t sticking;

    friend bool operator==(const ArrowBlock&, const ArrowBlock&) = default;
};

static_assert(sizeof(ArrowBlock) == 0x4C);
static_assert(offsetof(ArrowBlock, sticking) == 0x48);
static_assert(StreamBlock<ArrowBlock>);

struct Arrow {
    static constexpr KindTag KIND_TAG = KindTag::ARROW;
    StreamKeys keys;
    EntityBase entity;
    ArrowBlock block;
};

}  // namespace wh::sim
