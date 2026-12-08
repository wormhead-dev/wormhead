// SPDX-License-Identifier: GPL-3.0-or-later
// The class tag an object's stream record starts with (its serializer's
// first byte), which WA.exe also asks of an object to tell the kinds apart.
#pragma once

#include <cstdint>

namespace wh::sim {

enum class KindTag : std::uint8_t {
    MANAGER_FRAME = 5,  // the game manager's first block
    MANAGER = 6,
    EVENT_LISTENER = 7,
    MINE = 8,
    TIMED_CHARGE = 9,
    TEAM = 10,
    PROJECTILE = 11,
    ARROW = 12,
    CRATE = 15,
    AIR_STRIKE = 17,
    WORM = 18,
    STRIKE_WORM = 19,
    GRAVESTONE = 21,
    DECOR = 23,
    FIRE = 24,
    GAS_CLOUD = 25,
    DRAGON_BALL = 26,
    LANDSCAPE_ENTITY = 28,
    OIL_DRUM = 30,
};

}  // namespace wh::sim
