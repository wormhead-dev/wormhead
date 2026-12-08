// SPDX-License-Identifier: GPL-3.0-or-later
// Message EXPLOSION_HIT: how hard an explosion hit an entity, which the entity tells the
// manager when the explosion asks for reports.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct ExplosionHit {
    static constexpr MessageId ID = MessageId::EXPLOSION_HIT;
    std::int32_t hit_percent = 0;  // [0] the hit, as a percentage of the explosion's strength
    friend bool operator==(const ExplosionHit&, const ExplosionHit&) = default;
};

static_assert(sizeof(ExplosionHit) == 4 && offsetof(ExplosionHit, hit_percent) == 0);
static_assert(WordLayout<ExplosionHit> && MessageType<ExplosionHit>);

}  // namespace wh::sim
