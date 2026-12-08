// SPDX-License-Identifier: GPL-3.0-or-later
// A fire's stream state: a burning blob of napalm, petrol or oil that falls
// with gravity and the wind, burns the landscape and what touches it, and
// spreads into smaller fires.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstdint>

namespace wh::sim {

// The twelve words a fire starts from (the effect's construction's payload).
// The fires it spreads into start from them too, one generation fewer.
struct FireLaunch {
    math::Fixed x;                 // [0]
    math::Fixed y;                 // [1]
    math::Fixed speed_x;           // [2]
    math::Fixed speed_y;           // [3]
    // [4] 0: it spreads both ways, a fire each; else the way its fires
    // spread, 1 right, -1 left (turned back where a wall blocks them).
    std::int32_t spread_way;
    std::int32_t unknown_1;
    std::int32_t damage;           // [6] what a touch costs a worm
    std::int32_t lifetime_ms;      // [7] how long its heat lasts; 0 is taken as 1
    std::int32_t spread_ms;        // [8] how long it burns before it spreads
    std::int32_t generations;      // [9] how many times its fires spread again
    // [10] nonzero: its heat falls by the turn and by what it burns instead
    // of frame by frame, and it scorches no landscape.
    std::int32_t lasting;
    std::int32_t team;             // [11] whose fire, 0 for nobody's

    friend bool operator==(const FireLaunch&, const FireLaunch&) = default;
};

static_assert(sizeof(FireLaunch) == 0x30);
static_assert(StreamBlock<FireLaunch>);

// Written after class tag 24 (0x74 bytes below logic version
// 41).
struct FireBlock {
    // Counts up 20 a frame while it is hot and has generations left;
    // at its launch's spread_ms it spreads, and then it is -1.
    std::int32_t spread_timer_ms;
    std::int32_t heat;             // 0xFFFF at its start; it goes out at 0
    std::int32_t flicker;          // its sprite's phase (drawing)
    std::int32_t cooling;          // its heat's loss a frame
    math::Fixed x;
    math::Fixed y;
    math::Fixed speed_x;
    math::Fixed speed_y;
    std::int32_t smoke;            // a puff each time it passes 1.0
    std::int32_t jitter_x;         // where its sprite shakes to (drawing)
    std::int32_t jitter_y;
    std::int32_t scorch;           // a scorch mark in the landscape each time it passes 1.0
    std::int32_t hurt_cooldown_ms; // until it can burn something again
    std::int32_t blown;            // an explosion threw it; cleared when it slows below 5.0
    std::int32_t landed;           // it came to rest against the landscape
    std::int32_t burning;          // it burns the landscape and what it touches; cleared at the round's end
    std::uint32_t registered_frame;  // the frame it took its place among the match's fires
    std::int32_t registry_slot;
    FireLaunch launch;

    friend bool operator==(const FireBlock&, const FireBlock&) = default;
};

static_assert(sizeof(FireBlock) == 0x78);
static_assert(StreamBlock<FireBlock>);

struct Fire {
    static constexpr KindTag KIND_TAG = KindTag::FIRE;
    StreamKeys keys;
    FireBlock block;
    // Not in the stream: the low byte of the match's count of fires
    // lit when it was, which a frontend draws it by.
    std::uint32_t sprite_key = 0;
    // Not in the stream, and only while it spreads below logic version 60:
    // `replaced`, its first fire took its place among the
    // match's fires; `spreading`, -1 but while its fires are lit, then
    // whether it moved this frame, which a fire it is given a frame by then
    // reads.
    bool replaced = false;
    std::int8_t spreading = -1;
};

}  // namespace wh::sim
