// SPDX-License-Identifier: GPL-3.0-or-later
// A timed charge's stream state: the entity base and the 0x60 bytes after its
// tag 9 (the timed charge's serializer). A worm sets one down with a placed
// weapon of mode 3; it spins for five seconds, gives off gas clouds for five
// more, then explodes. WA.exe's own weapon tables never place one, so no
// weapon of the game names it: the name says what it does.
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/stream_keys.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// What a timed charge is made from: the first four words of its weapon's
// launch settings.
struct TimedChargeSettings {
    std::int32_t spinning_sprite;  // [0] its sprite while the first countdown runs (drawing)
    std::int32_t burning_sprite;   // [1] its sprite after (drawing)
    std::int32_t gas_strength;     // [2] the poison of the clouds it gives off
    std::int32_t blast_strength;   // [3] its explosion's

    friend bool operator==(const TimedChargeSettings&, const TimedChargeSettings&) = default;
};

static_assert(sizeof(TimedChargeSettings) == 0x10);

struct TimedChargeBlock {
    std::int32_t spin_ms{};        // 5000, counted down 20 a frame to 0
    std::int32_t fuse_ms{};        // 5000, counted down 20 a frame once spin_ms is 0
    std::int32_t fuse_total_ms{};  // 5000, how much of the fuse has burnt is drawn
    std::int32_t floating{};       // it was afloat last frame
    std::int32_t handle_slot{};    // its slot in the entity-handle registry
    std::int32_t sunk{};           // under water it collides with the water's layer only
    std::int32_t turn{};           // +1310 a frame, its sprite's turn while it spins (drawing)
    // +59637 a frame while it burns above water; a gas cloud each
    // wrap.
    std::int32_t gas_phase{};
    std::int32_t bubble_phase{};  // +0x4000 a frame under water; a bubble each wrap
    LaunchParams launch{};         // its team is the launch's first word
    TimedChargeSettings settings{};

    friend bool operator==(const TimedChargeBlock&, const TimedChargeBlock&) = default;
};

static_assert(sizeof(TimedChargeBlock) == 0x60);
static_assert(offsetof(TimedChargeBlock, launch) == 0x24);
static_assert(StreamBlock<TimedChargeBlock>);

struct TimedCharge {
    static constexpr KindTag KIND_TAG = KindTag::TIMED_CHARGE;
    StreamKeys keys;
    EntityBase entity;
    TimedChargeBlock block;
};

}  // namespace wh::sim
