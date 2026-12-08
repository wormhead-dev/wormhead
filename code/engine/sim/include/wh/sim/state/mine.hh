// SPDX-License-Identifier: GPL-3.0-or-later
// A mine's stream state: the entity base and the 0x98 bytes after its tag 8
// (the object's serializer; 0x94 below logic version 30). Mines are
// placed at the start or laid by a worm; one arms, waits for a worm to come
// near, then counts its fuse down and explodes, unless it is a dud.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstdint>

namespace wh::sim {

// What a mine is made from: the eight words of its weapon's launch settings, or
// of the start's placement.
struct MineSettings {
    std::int32_t trigger_radius;   // [0] pixels, |dx| + |dy|
    std::int32_t arm_ms;           // [1] the delay before it arms; 0 at once, negative once it rests
    std::uint32_t target_layers;   // [2] the world lists whose entities set it off, layer_bit()s
    std::int32_t fuse_ms;          // [3] negative draws a fuse when it is set off
    std::int32_t unknown_1;
    std::int32_t unknown_2;
    std::int32_t strength;         // [6] its explosion's
    std::int32_t unknown_3;

    friend bool operator==(const MineSettings&, const MineSettings&) = default;
};

static_assert(sizeof(MineSettings) == 0x20);

// Where and how a mine starts (eleven words).
struct MineLaunch {
    std::int32_t team{};             // [0] whose it is, 0 for nobody's
    std::int32_t worm{};
    math::Fixed x{};                 // [2]
    math::Fixed y{};                 // [3]
    math::Fixed speed_x{};           // [4]
    math::Fixed speed_y{};           // [5]
    std::array<std::int32_t, 5> shot{};

    friend bool operator==(const MineLaunch&, const MineLaunch&) = default;
};

static_assert(sizeof(MineLaunch) == 0x2C);

struct MineBlock {
    // The frame it took its place among the match's mines; the
    // oldest gives its place up when they are full.
    std::int32_t registered_frame{};
    std::int32_t registry_slot{};     // its place among them
    // A worm in reach sets it off; it is cleared at the round's end
    // (message ROUND_OVER).
    std::int32_t proximity_on{};
    // With dud set, a hit sets it off; it is cleared while it rests
    // and nothing else sets it.
    std::int32_t struck{};
    std::int32_t sunk{};              // under water it collides with the water's layer only
    std::int32_t handle_slot{};       // its slot in the entity-handle registry
    std::uint32_t target_layers{};    // settings [2]
    std::int32_t fuse_ms{};           // settings [3], counted down 20 a frame once set off
    std::int32_t arm_ms{};            // settings [1], counted down 20 a frame
    std::int32_t trigger_radius{};    // settings [0]; a dud's becomes -1 (0 below logic version 31)
    std::int32_t strength{};          // settings [6]
    std::int32_t set_off{};           // its fuse is running
    std::int32_t fuse_quarter{};      // the fuse's last quarter second, for the camera (drawing)
    std::int32_t floating{};          // it was afloat last frame
    std::int32_t unknown_1{};
    std::int32_t dud{};               // its fuse ran out and it did not go off
    std::int32_t never_dud{};         // a laid mine's (a mine's construction's last argument)
    std::uint32_t bubble_phase{};     // +0x4000 a frame under water; a bubble each wrap
    MineLaunch launch{};              // its team is the launch's first word
    MineSettings settings{};
    // +1/(4 * (2.5 - |speed|)) a frame (at least 1/65536), a check
    // for worms in reach each time it passes 1.0; at rest it is pulled
    // toward the frame's tenth of a turn.
    std::int32_t check_phase{};

    friend bool operator==(const MineBlock&, const MineBlock&) = default;
};

static_assert(sizeof(MineBlock) == 0x98);
static_assert(StreamBlock<MineBlock>);

struct Mine {
    static constexpr KindTag KIND_TAG = KindTag::MINE;
    StreamKeys keys;
    EntityBase entity;
    MineBlock block;
};

}  // namespace wh::sim
