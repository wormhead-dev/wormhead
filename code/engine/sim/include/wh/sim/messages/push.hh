// SPDX-License-Identifier: GPL-3.0-or-later
// Message PUSH: a weapon's push on an entity, by the payload's own amounts.
// Close-combat weapons send it to every entity in reach; a worm also takes
// the damage (as its own frame takes message PUSH).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// What struck, by the push's sender (word 0). A worm takes each its own way
// (as its own frame takes message PUSH): fire and the arrow throw it into states SLIDING and
// TUMBLING, any other into FLYING; the axe takes a share of its health; the drill and the
// blow torch hurt less with each strike of a burst.
enum class PushKind : std::int32_t {
    PROD = 0,
    FIRE = 1,
    DRILL = 2,
    GUNFIRE = 3,
    KAMIKAZE = 4,
    DRAGON_BALL = 5,
    BASEBALL_BAT = 6,
    BLOW_TORCH = 7,
    FIRE_PUNCH = 8,
    ARROW = 9,
    AXE = 10,
};

struct Push {
    static constexpr MessageId ID = MessageId::PUSH;
    PushKind kind = PushKind::PROD;  // [0] what struck
    math::Fixed x{};          // [1] where the strike came from
    math::Fixed y{};          // [2]
    std::int32_t dx = 0;      // [3] raw 16.16
    std::int32_t dy = 0;      // [4] raw 16.16
    std::int32_t damage = 0;  // [5]
    std::int32_t team = 0;    // [6] the striker's, 0 for nobody's
    friend bool operator==(const Push&, const Push&) = default;
};

static_assert(sizeof(Push) == 28 && offsetof(Push, x) == 4 && offsetof(Push, y) == 8 && offsetof(Push, dx) == 12 &&
              offsetof(Push, dy) == 16 && offsetof(Push, damage) == 20 && offsetof(Push, team) == 24);
static_assert(WordLayout<Push> && MessageType<Push>);

}  // namespace wh::sim
