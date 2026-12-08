// SPDX-License-Identifier: GPL-3.0-or-later
// A strike's stream state: the 0x1D4 bytes after its tag 17
// (the cluster drop's serializer). A targeted weapon calls one in: it
// flies across the map high above it, dropping its mines or shots over the
// target, all at once or one a frame as it passes.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// What it drops, from the weapon's definition.
enum class AirStrikeDrop : std::int32_t {
    MINES = 0,
    STRIKE_WORMS = 1,  // the strike worm; none of WA.exe's own strikes
    SHOTS = 2,
};

// The weapon's definition from its type on, as the strike keeps it.
struct AirStrikeWeapon {
    std::int32_t type;
    // Nonzero drops one a frame as it passes over the target;
    // otherwise all drop at once where it is called in.
    std::int32_t one_by_one;
    std::int32_t drops;         // how many it drops
    std::int32_t spacing;       // pixels between drops
    // A drop's sideways speed, in 25ths of the strike's.
    std::int32_t drop_speed;
    std::int32_t sound;         // queued as it is called in (AIR_STRIKE follows the strike)
    AirStrikeDrop drop;
    // The drops' settings: a mine's eight words, or a shot's launch
    // settings as a projectile's construction takes them.
    std::array<std::uint8_t, 0x178> drop_settings;

    friend bool operator==(const AirStrikeWeapon&, const AirStrikeWeapon&) = default;
};

static_assert(sizeof(AirStrikeWeapon) == 0x194);

// The cluster drop's stream block.
struct AirStrikeBlock {
    std::int32_t age{};           // +0x4000 a frame
    std::int32_t over_target{};   // it came within its drop reach of the target
    math::Fixed x{};
    math::Fixed y{};              // 208 pixels above the map's top
    // How far from the target across it starts to drop, 16.16.
    std::int32_t drop_reach{};
    AirStrikeWeapon weapon{};
    // The worm's launch; its target is where to drop, its speed across
    // the way the strike flies.
    LaunchParams launch{};

    friend bool operator==(const AirStrikeBlock&, const AirStrikeBlock&) = default;
};

static_assert(sizeof(AirStrikeBlock) == 0x1D4);
static_assert(offsetof(AirStrikeBlock, launch) == 0x1A8);
static_assert(StreamBlock<AirStrikeBlock>);

struct AirStrike {
    static constexpr KindTag KIND_TAG = KindTag::AIR_STRIKE;
    StreamKeys keys;
    AirStrikeBlock block;
};

}  // namespace wh::sim
