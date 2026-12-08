// SPDX-License-Identifier: GPL-3.0-or-later
// The game's scheme data: the extended options a scheme without them gets,
// and the first non-standard power of each weapon.
#include <game_files/scheme_data.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::assets::scheme_data {

namespace {

// The extended options' bytes. An option left out is 0.
class ExtendedBytes {
public:
    consteval void set(ExtendedOption option, std::uint32_t value, std::size_t width) {
        for (std::size_t byte = 0; byte < width; ++byte) {
            bytes_.at(std::to_underlying(option) + byte) = static_cast<std::uint8_t>(value >> (8 * byte));
        }
    }

    [[nodiscard]] consteval const std::array<std::uint8_t, SCHEME_EXTENDED_SIZE>& bytes() const { return bytes_; }

private:
    std::array<std::uint8_t, SCHEME_EXTENDED_SIZE> bytes_{};
};

// The extended options a scheme without them gets.
constexpr auto EXTENDED_DEFAULTS = []() consteval {
    ExtendedBytes extended;
    extended.set(ExtendedOption::WIND_VALUE, 100U, 2);
    extended.set(ExtendedOption::WIND_BIAS, 15U, 1);
    extended.set(ExtendedOption::GRAVITY, 0x3D70U, 4);
    extended.set(ExtendedOption::TERRAIN_FRICTION, 0xF5C2U, 4);
    extended.set(ExtendedOption::ROPE_PUSHES_WORM, 255U, 1);
    extended.set(ExtendedOption::BLOOD_LEVEL, 255U, 1);
    extended.set(ExtendedOption::NO_CRATE_PROBABILITY, 255U, 1);
    extended.set(ExtendedOption::MAX_CRATE_DROPS, 5U, 2);
    extended.set(ExtendedOption::SUDDEN_DEATH_DISABLES_SELECT, 1U, 1);
    extended.set(ExtendedOption::SUDDEN_DEATH_WORM_DAMAGE, 5U, 1);
    extended.set(ExtendedOption::EXPLOSIONS_PUSH_ALL_OBJECTS, 128U, 1);
    extended.set(ExtendedOption::UNDETERMINED_CRATES, 128U, 1);
    extended.set(ExtendedOption::UNDETERMINED_FUSES, 128U, 1);
    extended.set(ExtendedOption::PAUSE_TIMER_WHILE_FIRING, 1U, 1);
    extended.set(ExtendedOption::PNEUMATIC_DRILL_MODIFICATION, 128U, 1);
    extended.set(ExtendedOption::PETROL_TURN_DECAY, 0x3332U, 2);
    extended.set(ExtendedOption::PETROL_TOUCH_DECAY, 30U, 1);
    extended.set(ExtendedOption::MAX_INGAME_FIRES, 200U, 2);
    extended.set(ExtendedOption::MAX_SPEED, 0x200000U, 4);
    extended.set(ExtendedOption::MAX_ROPE_SPEED, 0x100000U, 4);
    extended.set(ExtendedOption::MAX_JETPACK_SPEED, 0x50000U, 4);
    extended.set(ExtendedOption::SPEED, 0x10000U, 4);
    extended.set(ExtendedOption::INDIAN_ROPE_GLITCH, 128U, 1);
    extended.set(ExtendedOption::HERD_DOUBLING_GLITCH, 128U, 1);
    extended.set(ExtendedOption::JET_PACK_BUNGEE_GLITCH, 1U, 1);
    extended.set(ExtendedOption::ANGLE_CHEAT_GLITCH, 1U, 1);
    extended.set(ExtendedOption::GLIDE_GLITCH, 1U, 1);
    extended.set(ExtendedOption::FLOATING_WEAPON_GLITCH, 1U, 1);
    extended.set(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH, 0x10000U, 4);
    extended.set(ExtendedOption::TERRAIN_OVERLAP_PHASING_GLITCH, 128U, 1);
    extended.set(ExtendedOption::HEALTH_CRATES_CURE_POISON, 1U, 1);
    extended.set(ExtendedOption::SHEEP_HEAVEN_BITMASK, 7U, 1);
    extended.set(ExtendedOption::DOUBLE_TIME_STACK_LIMIT, 1U, 1);
    return extended.bytes();
}();

// Per weapon, the first power the game counts as non-standard.
constexpr auto POWER_LIMITS = []() consteval {
    std::array<std::uint8_t, 39> limits{};
    const auto set = [&limits](SchemeWeapon weapon, std::uint8_t limit) consteval {
        limits.at(std::to_underlying(weapon)) = limit;
    };
    set(SchemeWeapon::BAZOOKA, 20);
    set(SchemeWeapon::HOMING_MISSILE, 20);
    set(SchemeWeapon::MORTAR, 15);
    set(SchemeWeapon::GRENADE, 20);
    set(SchemeWeapon::CLUSTER_BOMB, 15);
    set(SchemeWeapon::SKUNK, 10);
    set(SchemeWeapon::PETROL_BOMB, 20);
    set(SchemeWeapon::BANANA_BOMB, 15);
    set(SchemeWeapon::HANDGUN, 20);
    set(SchemeWeapon::SHOTGUN, 20);
    set(SchemeWeapon::UZI, 20);
    set(SchemeWeapon::MINIGUN, 20);
    set(SchemeWeapon::LONGBOW, 10);
    set(SchemeWeapon::AIR_STRIKE, 15);
    set(SchemeWeapon::NAPALM_STRIKE, 15);
    set(SchemeWeapon::MINE, 20);
    set(SchemeWeapon::FIRE_PUNCH, 20);
    set(SchemeWeapon::DRAGON_BALL, 20);
    set(SchemeWeapon::KAMIKAZE, 20);
    set(SchemeWeapon::PROD, 20);
    set(SchemeWeapon::AXE, 5);
    set(SchemeWeapon::BLOW_TORCH, 20);
    set(SchemeWeapon::PNEUMATIC_DRILL, 20);
    set(SchemeWeapon::GIRDER, 255);
    set(SchemeWeapon::NINJA_ROPE, 255);
    set(SchemeWeapon::PARACHUTE, 255);
    set(SchemeWeapon::BUNGEE, 255);
    set(SchemeWeapon::TELEPORT, 255);
    set(SchemeWeapon::DYNAMITE, 20);
    set(SchemeWeapon::SHEEP, 20);
    set(SchemeWeapon::BASEBALL_BAT, 20);
    set(SchemeWeapon::FLAME_THROWER, 20);
    set(SchemeWeapon::HOMING_PIGEON, 20);
    set(SchemeWeapon::MAD_COW, 20);
    set(SchemeWeapon::HOLY_GRENADE, 20);
    set(SchemeWeapon::OLD_WOMAN, 20);
    set(SchemeWeapon::SHEEP_LAUNCHER, 20);
    set(SchemeWeapon::SUPER_SHEEP, 20);
    set(SchemeWeapon::MOLE_BOMB, 20);
    return limits;
}();

}  // namespace

std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended_defaults() { return EXTENDED_DEFAULTS; }

std::span<const std::uint8_t, 39> power_limits() { return POWER_LIMITS; }

}  // namespace wh::assets::scheme_data
