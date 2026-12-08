// SPDX-License-Identifier: GPL-3.0-or-later
// A strike worm's stream state: the entity base, the 0x54 bytes after its
// tag 19 and its body's animation (the strike worm's serializer). A strike of
// drop kind 1 drops them: a worm's body, in the moving worms' list, that
// rolls and flies with a worm's sprites, says its team's lines, takes the
// crates it touches for worm `slot` of its team, and once it rests says its
// last words and explodes. WA.exe's own weapon tables have no strike of
// that kind, and WA.exe's reader has no case for tag 19, so a snapshot
// holding one does not read back.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>
#include <wh/sim/state/worm.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// Its states, the worm's numbers for the same sprites.
enum class StrikeWormState : std::int32_t {
    RESTING = 101,          // breathing (wbrth1): at rest, it dies
    LANDED = 118,           // after a hard landing or a slide
    LANDING = 122,          // wland1, wland2 or wjapbak
    FALLING = 126,          // wfall
    SLIDING = 127,          // wslide
    ROLLING = 128,          // wroll, turned with its angle
    FLYING = 129,           // wfly1, turned along its speed
    DYING = 130,            // wdie, its last words, then it explodes
    DROWNING = 133,
    UNKNOWN_136 = 136,
    SKIMMING = 137,         // as FLYING, after it skimmed off the water
    UNKNOWN_139 = 139,
};

struct StrikeWormBlock {
    std::int32_t team;
    std::int32_t slot;             // the worm of its team whose crates it takes
    std::int32_t handle_slot;      // its slot in the entity-handle registry
    std::int32_t ground_slope;     // under it, once probed
    std::int32_t probe_ground;     // the slope is probed at its next rest
    std::int32_t voice_cooldown;   // frames before a bump says something again
    std::int32_t facing_frame;     // the frame its facing last turned in a collision
    std::int32_t facing;           // -1 or 1
    SlopeStance slope_direction;  // the slope's side by its facing
    std::int32_t last_words;       // said while it dies
    std::int32_t dust;             // a puff each time it passes 1.0
    std::int32_t dust_rate;        // raised by its bumps, down 6553 a frame
    std::int32_t smoke;
    std::int32_t smoke_rate;       // never raised
    std::int32_t bubbles;          // +0x4000 a frame while it drowns
    std::int32_t hard_landing;     // it landed hard; its pop sounds as it gets up
    std::int32_t peak_speed_x;     // its fastest bump since it rested
    std::int32_t peak_speed_y;
    std::uint32_t layers;          // what it collides with once placed
    std::int32_t off_map;          // past the map's side last frame
    std::int32_t unknown_1;

    friend bool operator==(const StrikeWormBlock&, const StrikeWormBlock&) = default;
};

static_assert(sizeof(StrikeWormBlock) == 0x54);
static_assert(offsetof(StrikeWormBlock, layers) == 0x48);
static_assert(StreamBlock<StrikeWormBlock>);

struct StrikeWorm {
    static constexpr KindTag KIND_TAG = KindTag::STRIKE_WORM;
    StreamKeys keys;
    EntityBase entity;
    StrikeWormBlock block;
    AnimationBlock animation;  // written after tag 0x20
};

}  // namespace wh::sim
