// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/weapon_names.hh>

#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>

#include <array>
#include <cstddef>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

// In the scheme's order: the weapons window's 39, then the six utilities.
constexpr auto WEAPON_NAMES = std::to_array<std::string_view>({
    "Bazooka",      "Homing Missile", "Mortar",          "Grenade",      "Cluster Bomb",
    "Skunk",        "Petrol Bomb",    "Banana Bomb",     "Handgun",      "Shotgun",
    "Uzi",          "Minigun",        "Longbow",         "Air Strike",   "Napalm Strike",
    "Mine",         "Fire Punch",     "Dragon Ball",     "Kamikaze",     "Prod",
    "Battle Axe",   "Blow Torch",     "Pneumatic Drill", "Girder",       "Ninja Rope",
    "Parachute",    "Bungee",         "Teleport",        "Dynamite",     "Sheep",
    "Baseball Bat", "Flame Thrower",  "Homing Pigeon",   "Mad Cow",      "Holy Hand Grenade",
    "Old Woman",    "Sheep Launcher", "Super Sheep",     "Mole Bomb",    "Jet Pack",
    "Low Gravity",  "Laser Sight",    "Fast Walk",       "Invisibility", "Damage x2",
});
static_assert(WEAPON_NAMES.size() == assets::SCHEME_WEAPON_COUNT);

constexpr auto SUPER_WEAPON_NAMES = std::to_array<std::string_view>({
    "Freeze",        "Super Banana Bomb", "Mine Strike",     "Girder Starter Pack", "Earthquake",   "Scales of Justice",
    "Ming Vase",     "Carpet Bomb",       "Magic Bullet",    "Nuclear Test",        "Select Worm",  "Salvation Army",
    "Mole Squadron", "MB Bomb",           "Concrete Donkey", "Suicide Bomber",      "Sheep Strike", "Mail Strike",
    "Armageddon",
});
static_assert(SUPER_WEAPON_NAMES.size() == assets::SCHEME_SUPER_WEAPON_COUNT);

// In the team file's order.
constexpr std::array<assets::SchemeWeapon, assets::TEAM_WEAPON_COUNT> TEAM_WEAPONS{
    assets::SchemeWeapon::FLAME_THROWER, assets::SchemeWeapon::MOLE_BOMB,      assets::SchemeWeapon::OLD_WOMAN,
    assets::SchemeWeapon::HOMING_PIGEON, assets::SchemeWeapon::SHEEP_LAUNCHER, assets::SchemeWeapon::MAD_COW,
    assets::SchemeWeapon::HOLY_GRENADE,  assets::SchemeWeapon::SUPER_SHEEP,
};

}  // namespace

std::string_view scheme_weapon_name(assets::SchemeWeapon weapon) {
    return WEAPON_NAMES.at(static_cast<std::size_t>(std::to_underlying(weapon)));
}

std::string_view super_weapon_name(assets::SchemeSuperWeapon weapon) {
    return SUPER_WEAPON_NAMES.at(static_cast<std::size_t>(std::to_underlying(weapon)));
}

assets::SchemeWeapon scheme_weapon_of(assets::TeamWeapon weapon) {
    return TEAM_WEAPONS.at(static_cast<std::size_t>(std::to_underlying(weapon)));
}

}  // namespace wh::app
