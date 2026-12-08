// SPDX-License-Identifier: GPL-3.0-or-later
// A Dragon Ball's stream state: the 0x54 bytes after its tag 26 (its
// serializer). The worm throws it: it flies straight across, and the
// first worm or object in its path takes its push.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// The Dragon Ball's stream block.
struct DragonBallBlock {
    math::Fixed x;
    math::Fixed y;
    std::int32_t spin;          // +6553 a frame (drawing)
    // From the weapon's options on, copied from its definition.
    std::int32_t options;       // the weapon's options
    std::int32_t hit_sound;     // the weapon's parameter, queued where it hits
    std::int32_t sprite;        // drawing
    std::int32_t damage;        // its push's
    std::int32_t degrees;       // the push's angle, from straight up toward its way
    std::int32_t strength;      // the push's, in tenths
    std::int32_t range_ms;      // -20 a frame; at 0 it bursts
    LaunchParams launch;        // its speed across is a sixth of its step

    friend bool operator==(const DragonBallBlock&, const DragonBallBlock&) = default;
};

static_assert(sizeof(DragonBallBlock) == 0x54);
static_assert(offsetof(DragonBallBlock, launch) == 0x28);
static_assert(StreamBlock<DragonBallBlock>);

struct DragonBall {
    static constexpr KindTag KIND_TAG = KindTag::DRAGON_BALL;
    StreamKeys keys;
    DragonBallBlock block;
};

}  // namespace wh::sim
