// SPDX-License-Identifier: GPL-3.0-or-later
// A worm's state: what it is doing, kept in its entity's state field and
// mirrored in its record. Beside it, its position lock and its stance on a
// slope.
#pragma once

#include <cstdint>

namespace wh::sim {

// A worm's position lock: message ARM_POSITION_LOCK arms it, and its first key or
// message CAPTURE_POSITION_LOCK makes it take hold where the worm stands; the hold's progress then
// runs to 1.0 and the lock is off again.
enum class PositionLock : std::uint32_t {
    OFF = 0,
    ARMED = 1,
    HOLDING = 2,
};

// The stance a worm takes on the slope it faces: the ground ahead
// rises or drops more than a third of a pixel per pixel, and it eases back
// to level once the ground ahead stops rising or dropping. A value from a
// state stream outside these stays as it is.
enum class SlopeStance : std::int32_t {
    UPHILL = -1,
    LEVEL = 0,
    DOWNHILL = 1,
};

enum class WormState : std::int32_t {
    AWAITING_SPAWN = 100,    // waits to be placed
    IDLE = 101,
    WALKING = 102,
    AIMING = 103,
    CHARGING = 104,         // power builds for a charged shot
    FIRING = 105,
    RECOIL = 106,           // the shot has left
    BURST_PAUSE = 107,       // the pause between a burst's shots
    FIRE_PUNCH = 108,  // the Fire Punch throws the worm upward, striking
    KAMIKAZE = 109,  // flies along the aim, cutting a tunnel, and explodes
    PNEUMATIC_DRILL = 110,  // drills down for the weapon's time
    TELEPORTING = 111,  // the Teleport: gone, then back at the target
    SHOOTING_ROPE = 112,    // the ninja rope flies out; it ends in aim, or at rest without a weapon
    BLOW_TORCH = 113,
    AXE = 114,
    KNOCKED = 115,          // flung while a projectile
    SETTLING = 116,         // waits for the physics to stop
    SUICIDE_BOMBER = 117,
    LANDING_HARD = 118,
    JUMP_WIND_UP = 119,
    JET_PACK = 120,
    JUMPING = 121,
    LANDING = 122,
    NINJA_ROPE = 123,
    BUNGEE = 124,
    PARACHUTE = 125,
    FALLING = 126,
    SLIDING = 127,
    FLYING = 128,
    TUMBLING = 129,
    FALLEN = 130,           // lies where it landed; may die
    OFF_SIDE = 131,
    LANDED_DEAD = 132,
    DROWNING = 133,
    SWIMMING = 134,
    DEAD = 135,
    STUCK = 136,
    TUMBLING_NEW = 137,
    FIRING_AGAIN = 138,      // a later shot of the weapon
    IDLE_BLOCKED = 139,
};

// The jet pack, the ninja rope, the bungee and the parachute: the states in
// which a worm keeps control of a weapon in use, and keeps it when hit
// (the kept control test).
[[nodiscard]] constexpr bool keeps_weapon_control(WormState state) {
    return state == WormState::JET_PACK || state == WormState::NINJA_ROPE || state == WormState::BUNGEE ||
           state == WormState::PARACHUTE;
}

}  // namespace wh::sim
