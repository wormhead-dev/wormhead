// SPDX-License-Identifier: GPL-3.0-or-later
// The bitmap resources in WA.exe 3.8.1 that its Weapon Options screen draws
// as the weapons' icons (one a tile; each tile names its weapon by its WP_H_
// hint). The
// utilities, the Aqua Sheep, Skip Go and Surrender have no tile, so no icon.
#pragma once

#include <wh/ids/weapon.hh>

#include <array>
#include <cstdint>
#include <optional>

namespace wh::ids {

// A kind with no icon.
inline constexpr std::uint16_t NO_WEAPON_ICON = 0;

// Each kind's icon resource, by its place in the weapon table.
inline constexpr std::array<std::uint16_t, WEAPON_COUNT> WEAPON_ICON_RESOURCES{
    NO_WEAPON_ICON,  // None
    139,             // Bazooka
    155,             // Homing Missile
    166,             // Mortar
    171,             // Homing Pigeon
    190,             // Sheep Launcher
    151,             // Grenade
    144,             // Cluster Bomb
    137,             // Banana Bomb
    189,             // Battle Axe
    332,             // Earthquake
    178,             // Shotgun
    152,             // Handgun
    186,             // Uzi
    165,             // Minigun
    158,             // Longbow
    149,             // Fire Punch
    148,             // Dragon Ball
    157,             // Kamikaze
    338,             // Suicide Bomber
    173,             // Prod
    147,             // Dynamite
    162,             // Mine
    177,             // Sheep
    181,             // Super Sheep
    NO_WEAPON_ICON,  // Aqua Sheep
    191,             // Mole Bomb
    187,             // Air Strike
    167,             // Napalm Strike
    352,             // Mail Strike
    163,             // Mine Strike
    334,             // Mole Squadron
    140,             // Blow Torch
    146,             // Pneumatic Drill
    150,             // Girder
    138,             // Baseball Bat
    335,             // Girder Starter Pack
    174,             // Ninja Rope
    141,             // Bungee
    169,             // Parachute
    184,             // Teleport
    331,             // Scales of Justice
    180,             // Super Banana Bomb
    153,             // Holy Hand Grenade
    185,             // Flame Thrower
    345,             // Salvation Army
    349,             // MB Bomb
    170,             // Petrol Bomb
    188,             // Skunk
    164,             // Ming Vase
    354,             // Sheep Strike
    346,             // Carpet Bomb
    159,             // Mad Cow
    135,             // Old Woman
    347,             // Concrete Donkey
    333,             // Indian Nuclear Test
    337,             // Armageddon
    NO_WEAPON_ICON,  // Skip Go
    NO_WEAPON_ICON,  // Surrender
    353,             // Select Worm
    336,             // Freeze
    348,             // Magic Bullet
    NO_WEAPON_ICON,  // Jet Pack
    NO_WEAPON_ICON,  // Low Gravity
    NO_WEAPON_ICON,  // Fast Walk
    NO_WEAPON_ICON,  // Laser Sight
    NO_WEAPON_ICON,  // Invisibility
    NO_WEAPON_ICON,  // Damage x2
    NO_WEAPON_ICON,  // Crate Spy
    NO_WEAPON_ICON,  // Double Time
    NO_WEAPON_ICON,  // Crate Shower
};

// Kind `kind`'s icon resource, none for a kind without one.
constexpr std::optional<std::uint16_t> weapon_icon_resource(Weapon kind) {
    const std::uint16_t resource = WEAPON_ICON_RESOURCES.at(weapon_index(kind));
    return resource == NO_WEAPON_ICON ? std::nullopt : std::optional(resource);
}

}  // namespace wh::ids
