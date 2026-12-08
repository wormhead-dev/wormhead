// SPDX-License-Identifier: GPL-3.0-or-later
// Messages EXPLOSION and EXPLOSION_WARNING: an explosion, and a projectile's warning of one on its
// way (it fills seven words, 1032 bytes). The manager passes 28 down the whole
// tree: every entity takes its push, a worm loses health by it, and the
// landscape entity cuts the crater and throws the effects.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// What made an explosion (word 0), which picks its sound and its smoke: a
// worm's death puff, a plain explosion (one of three sounds, and a word over a
// big one), or a gun's pellet, its kind from the weapon. The minigun's,
// handgun's and Uzi's pellets ricochet one time in sixteen. A weapon table can
// hold any other value, which sounds nothing.
enum class BlastKind : std::int32_t {
    PUFF = 0,
    PLAIN = 1,
    SHOTGUN = 2,
    MINIGUN = 3,
    HANDGUN = 4,
    UZI = 5,
};

template <MessageId Id>
struct BlastMessage {
    static constexpr MessageId ID = Id;
    BlastKind kind = BlastKind::PUFF;  // [0]
    math::Fixed x{};                // [1]
    math::Fixed y{};                // [2]
    std::int32_t push_percent = 0;  // [3] scales the push an entity takes
    std::int32_t strength = 0;      // [4] the push's reach and the crater's size
    std::int32_t reports = 0;       // [5] nonzero: each entity hit sends message EXPLOSION_HIT
    std::int32_t team = 0;          // [6] whose explosion, 0 for nobody's
    friend bool operator==(const BlastMessage&, const BlastMessage&) = default;
};

using Explosion = BlastMessage<MessageId::EXPLOSION>;
using ExplosionWarning = BlastMessage<MessageId::EXPLOSION_WARNING>;

static_assert(sizeof(Explosion) == 28 && offsetof(Explosion, kind) == 0 && offsetof(Explosion, x) == 4 &&
              offsetof(Explosion, y) == 8 && offsetof(Explosion, push_percent) == 12 &&
              offsetof(Explosion, strength) == 16 && offsetof(Explosion, reports) == 20 &&
              offsetof(Explosion, team) == 24);
static_assert(WordLayout<Explosion> && MessageType<Explosion> && MessageType<ExplosionWarning>);

}  // namespace wh::sim
