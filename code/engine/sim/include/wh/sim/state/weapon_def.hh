// SPDX-License-Identifier: GPL-3.0-or-later
// A weapon's definition (the weapon definition, 0x1D0 bytes): built from the scheme
// when the match is set up and never changed, so it is setup, not state. A
// worm's selected weapon points at its kind's entry.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/sim/checksum/stream_block.hh>

#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

// The kinds are wh-ids's (wh-assets reads them from mission files too).
using ids::Weapon;
using ids::WEAPON_COUNT;

// A weapon kind from a raw number: a worm's held or kept weapon, which stay
// unsigned because the game checks their range unsigned, or a table index.
// Any number round-trips; a kind's range is checked where it is read.
template <std::integral T>
[[nodiscard]] constexpr Weapon weapon_kind(T raw) {
    return static_cast<Weapon>(raw);
}

// The utilities: the Jet Pack and every kind after it.
[[nodiscard]] constexpr bool utility(Weapon weapon) {
    constexpr auto COUNT =
        static_cast<std::uint32_t>(std::to_underlying(Weapon::CRATE_SHOWER) - std::to_underlying(Weapon::JET_PACK));
    return static_cast<std::uint32_t>(std::to_underlying(weapon) - std::to_underlying(Weapon::JET_PACK)) <= COUNT;
}

// How the worm aims and uses a weapon. The built-in weapons of each style
// are named beside it.
enum class AimStyle : std::int32_t {
    NONE = 0,
    AIMED = 1,     // the crosshair, then a launch or a shot: the launchers, the thrown bombs, the guns
    PLACED = 2,    // set down beside the worm: Dynamite, the Mine, the sheep, the Mole Bomb, the walkers
    TARGETED = 3,  // at a point picked with the cursor: the strikes, the MB Bomb, the Concrete Donkey
    IN_PLACE = 4,  // used where the worm stands: close combat, the tools, the ropes, the utilities
};

// What an aimed weapon is (its type under AimStyle::AIMED), named after the
// weapons of each type.
enum class AimedType : std::int32_t {
    UZI = 1,
    THROWN = 2,  // the Grenade, the Cluster, Banana and Super Banana Bombs, the Holy Grenade, the Petrol Bomb
    BAZOOKA = 3,
    MINIGUN = 4,
    SHOTGUN = 5,
    HANDGUN = 6,
    HOMING_PIGEON = 7,  // and the Magic Bullet
    SHEEP_LAUNCHER = 8,
    FLAME_THROWER = 9,
    LONGBOW = 10,
    MORTAR = 11,
    HOMING_MISSILE = 12,
};

// How an aimed weapon fires (its options under AimStyle::AIMED).
enum class FiringMode : std::int32_t {
    STREAM = 1,       // a burst of `parameter` shots at a fixed speed: the Flame Thrower
    GUNFIRE = 2,      // a burst of bullets, each with the weapon's spread: the guns
    CHARGED = 3,      // the fire key's hold sets the power, unless the weapon fixes it
    FIXED_SPEED = 4,  // one shot at once, at a fixed speed: the Longbow
};

// What a placed weapon is (its type under AimStyle::PLACED).
enum class PlacedType : std::int32_t {
    SINGLE = 0,
    REPEATED = 1,  // the count setting's worth, 500 ms apart: the Mad Cow
};

// How a placed weapon leaves the worm (its options under AimStyle::PLACED).
enum class PlacingMode : std::int32_t {
    SET_DOWN = 1,  // the Mine
    DROPPED = 2,   // with its own small push (a percentage of its own): Dynamite, the sheep, the walkers
    TIMED_CHARGE = 3,  // none of the built-in weapons (TimedCharge)
};

// What a weapon used in place is (its type under AimStyle::IN_PLACE), named
// after the weapons of each type.
enum class InPlaceType : std::int32_t {
    FIRE_PUNCH = 1,
    BASEBALL_BAT = 2,
    DRAGON_BALL = 3,
    KAMIKAZE = 4,
    SUICIDE_BOMBER = 5,
    NINJA_ROPE = 6,
    BUNGEE = 7,
    PNEUMATIC_DRILL = 8,
    PROD = 9,
    TELEPORT = 10,
    BLOW_TORCH = 11,
    PARACHUTE = 12,
    SURRENDER = 13,
    SKIP_GO = 14,
    SELECT_WORM = 15,
    NUCLEAR_BOMB = 16,
    GIRDER = 17,  // and the Bridge Kit
    AXE = 18,
    UTILITY = 19,  // Low Gravity, Fast Walk, Laser Sight, Invisibility, Damage x2, Crate Spy, Double Time, Crate Shower
    FREEZE = 20,
    EARTH_QUAKE = 21,
    SCALES = 22,
    JET_PACK = 23,
    ARMAGEDDON = 24,
};

struct WeaponDef {
    // Where the game keeps the long and the short name; wh-sim
    // keeps the long one zero.
    std::uint32_t name;
    std::int32_t short_name;
    std::int32_t hotkey_group;  // the function key that cycles to it, -1 for none
    // Chosen, it stays the worm's weapon for its next turn (message SELECT_WEAPON).
    std::int32_t kept;
    std::int32_t defined;  // the scheme defines it
    std::int32_t shot_limit;  // the shots a turn allows
    std::int32_t starts_retreat;  // using it starts the retreat (messages WEAPON_USED, WEAPON_PUT_AWAY)
    std::int32_t retreat_time;  // negative for no retreat
    std::int32_t ends_turn;  // using it ends the turn's shooting
    std::int32_t drop_weight;  // its weight among the crates' weapons
    std::int32_t crate_payload;  // its count in a crate
    std::int32_t unused_1;
    AimStyle aim_style;
    // What it is within its aim style (aimed_type(), placed_type(),
    // in_place_type()).
    std::int32_t type;
    // Per-weapon settings, read differently by each weapon: how an
    // aimed or placed weapon fires (firing_mode, placing_mode), the jet
    // pack's fuel in its low byte, the ninja rope's swing mode in its third,
    // the Dragon Ball's sound.
    std::int32_t options;
    // A second setting; a utility's bit in its team's flags.
    std::int32_t parameter;
    // The rest, which each weapon reads its own way (weapons/weapon_settings.hh
    // in wh-sim's sources).
    std::array<std::uint8_t, 0x188> launch_data;
    // Two values past the end of every weapon's settings.
    std::int32_t unknown_1;
    std::int32_t unknown_2;

    friend bool operator==(const WeaponDef&, const WeaponDef&) = default;
};

static_assert(sizeof(WeaponDef) == 0x1D0);
static_assert(StreamBlock<WeaponDef>);

[[nodiscard]] constexpr AimedType aimed_type(const WeaponDef& weapon) { return static_cast<AimedType>(weapon.type); }

[[nodiscard]] constexpr PlacedType placed_type(const WeaponDef& weapon) { return static_cast<PlacedType>(weapon.type); }

[[nodiscard]] constexpr InPlaceType in_place_type(const WeaponDef& weapon) {
    return static_cast<InPlaceType>(weapon.type);
}

[[nodiscard]] constexpr FiringMode firing_mode(const WeaponDef& weapon) {
    return static_cast<FiringMode>(weapon.options);
}

[[nodiscard]] constexpr PlacingMode placing_mode(const WeaponDef& weapon) {
    return static_cast<PlacingMode>(weapon.options);
}

}  // namespace wh::sim
