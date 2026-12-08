// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::scheme -- WA.exe 3.8.1's game schemes: the .wsc files, the 17
// built-in SCHEMES resources, and the 402-byte body WA.exe keeps of the
// active scheme.
//
// A file is "SCHM", a signed version byte and a prefix of the body:
//   v1  216 bytes: 36 option bytes, 45 weapons x {ammo, power, delay, crate}
//   v2  292 bytes: and 19 super weapons x 4
//   v3  292 + n bytes, n 1-110: and the extended options
// Every loader fills the body to 402 bytes the same way: super weapons 0,
// extended options from WA.exe's defaults. The same blob, written by the
// same rule (classify_scheme), is the scheme of a .WAgame replay.
//
// The body is what a match setup reads; turning it into the match's
// settings is the setup's work, not this library's.
#pragma once

#include <wh/ids/weapon.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

class BuiltinSchemes;

inline constexpr std::uint32_t SCHEME_MAGIC = 0x4D484353;  // "SCHM"
inline constexpr std::size_t SCHEME_BODY_SIZE = 402;
inline constexpr std::size_t SCHEME_WEAPONS_OFFSET = 0x24;
inline constexpr std::size_t SCHEME_SUPER_WEAPONS_OFFSET = 0xD8;
inline constexpr std::size_t SCHEME_EXTENDED_OFFSET = 0x124;
inline constexpr std::size_t SCHEME_WEAPON_COUNT = 45;
inline constexpr std::size_t SCHEME_SUPER_WEAPON_COUNT = 19;
inline constexpr std::size_t SCHEME_EXTENDED_SIZE = 110;

enum class SchemeVersion : std::uint8_t {
    V1 = 1,
    V2 = 2,
    V3 = 3,
};

// The 36 option bytes, by body offset.
enum class SchemeOption : std::uint8_t {
    HOT_SEAT_DELAY = 0x00,
    RETREAT_TIME = 0x01,
    ROPE_RETREAT_TIME = 0x02,
    DISPLAY_ROUND_TIME = 0x03,
    AUTOMATIC_REPLAYS = 0x04,
    FALL_DAMAGE = 0x05,
    ARTILLERY_MODE = 0x06,
    UNKNOWN_07 = 0x07,  // nothing in WA.exe reads it
    STOCKPILING = 0x08,   // 0 off, 1 on, 2 anti
    WORM_SELECT = 0x09,   // 0 off, 1 on, 2 random
    SUDDEN_DEATH = 0x0A,  // 0 round ends, 1 nuclear test, 2 health drops to 1, 3 nothing
    WATER_RISE_RATE = 0x0B,
    WEAPON_CRATE_PROBABILITY = 0x0C,
    DONOR_CARDS = 0x0D,
    HEALTH_CRATE_PROBABILITY = 0x0E,
    HEALTH_CRATE_ENERGY = 0x0F,
    UTILITY_CRATE_PROBABILITY = 0x10,
    HAZARDOUS_OBJECTS = 0x11,
    MINE_DELAY = 0x12,
    DUD_MINES = 0x13,
    MANUAL_WORM_PLACEMENT = 0x14,
    INITIAL_WORM_ENERGY = 0x15,
    TURN_TIME = 0x16,   // signed
    ROUND_TIME = 0x17,  // signed: minutes, negative seconds
    NUMBER_OF_WINS = 0x18,
    BLOOD = 0x19,
    AQUA_SHEEP = 0x1A,
    SHEEP_HEAVEN = 0x1B,
    GOD_WORMS = 0x1C,
    INDESTRUCTIBLE_LAND = 0x1D,
    UPGRADED_GRENADE = 0x1E,
    UPGRADED_SHOTGUN = 0x1F,
    UPGRADED_BANANA = 0x20,
    UPGRADED_LONGBOW = 0x21,
    TEAM_WEAPONS = 0x22,
    SUPER_WEAPONS = 0x23,
};

// The 45 weapons, in scheme order.
enum class SchemeWeapon : std::uint8_t {
    BAZOOKA,
    HOMING_MISSILE,
    MORTAR,
    GRENADE,
    CLUSTER_BOMB,
    SKUNK,
    PETROL_BOMB,
    BANANA_BOMB,
    HANDGUN,
    SHOTGUN,
    UZI,
    MINIGUN,
    LONGBOW,
    AIR_STRIKE,
    NAPALM_STRIKE,
    MINE,
    FIRE_PUNCH,
    DRAGON_BALL,
    KAMIKAZE,
    PROD,
    AXE,
    BLOW_TORCH,
    PNEUMATIC_DRILL,
    GIRDER,
    NINJA_ROPE,
    PARACHUTE,
    BUNGEE,
    TELEPORT,
    DYNAMITE,
    SHEEP,
    BASEBALL_BAT,
    FLAME_THROWER,
    HOMING_PIGEON,
    MAD_COW,
    HOLY_GRENADE,
    OLD_WOMAN,
    SHEEP_LAUNCHER,
    SUPER_SHEEP,
    MOLE_BOMB,
    JET_PACK,
    LOW_GRAVITY,
    LASER_SIGHT,
    FAST_WALK,
    INVISIBILITY,
    DAMAGE_X2,
};

enum class SchemeSuperWeapon : std::uint8_t {
    FREEZE,
    SUPER_BANANA,
    MINE_STRIKE,
    GIRDER_STARTER_PACK,
    EARTHQUAKE,
    SCALES_OF_JUSTICE,
    MING_VASE,
    CARPET_BOMB,
    MAGIC_BULLET,
    INDIAN_NUCLEAR_TEST,
    SELECT_WORM,
    SALVATION_ARMY,
    MOLE_SQUADRON,
    MB_BOMB,
    CONCRETE_DONKEY,
    SUICIDE_BOMBER,
    SHEEP_STRIKE,
    MAIL_STRIKE,
    ARMAGEDDON,
};

// The weapon kind of each of the scheme's weapons and super weapons.
[[nodiscard]] ids::Weapon weapon_kind(SchemeWeapon weapon);
[[nodiscard]] ids::Weapon weapon_kind(SchemeSuperWeapon weapon);

// The extended options, by offset into their 110 bytes (OPTEXT_* names).
enum class ExtendedOption : std::uint8_t {
    DATA_VERSION = 0x00,
    CONSTANT_WIND = 0x04,
    WIND_VALUE = 0x05,
    WIND_BIAS = 0x07,
    GRAVITY = 0x08,
    TERRAIN_FRICTION = 0x0C,
    ROPE_PUSHES_WORM = 0x10,
    BLOOD_LEVEL = 0x11,
    UNRESTRICT_ROPE = 0x12,
    PLACE_WORMS_BY_ALLY = 0x13,
    NO_CRATE_PROBABILITY = 0x14,
    MAX_CRATE_DROPS = 0x15,
    SUDDEN_DEATH_DISABLES_SELECT = 0x17,
    SUDDEN_DEATH_WORM_DAMAGE = 0x18,
    PHASED_WORM_FRIENDS = 0x19,
    PHASED_WORM_ENEMIES = 0x1A,
    CIRCULAR_AIM = 0x1B,
    ANTI_LOCK_AIM = 0x1C,
    ANTI_LOCK_POWER = 0x1D,
    ADVANCE_WORM_DOESNT_END_HOT_SEAT = 0x1E,
    ADVANCE_WORM_ANY_TIME = 0x1F,
    BATTY_ROPE = 0x20,
    ROPE_ROLL_DROPS = 0x21,
    X_IMPACT_EFFECT = 0x22,
    KEEP_CONTROL_AFTER_BUMPING_HEAD = 0x23,
    KEEP_CONTROL_AFTER_SKIMMING = 0x24,
    FALL_DAMAGE_AFTER_EXPLOSIONS = 0x25,
    EXPLOSIONS_PUSH_ALL_OBJECTS = 0x26,
    UNDETERMINED_CRATES = 0x27,
    UNDETERMINED_FUSES = 0x28,
    PAUSE_TIMER_WHILE_FIRING = 0x29,
    LOSS_OF_CONTROL_DOESNT_END_TURN = 0x2A,
    WEAPONS_DONT_END_TURN = 0x2B,
    WEAPONS_DONT_END_TURN_ALL_WEAPONS = 0x2C,
    PNEUMATIC_DRILL_MODIFICATION = 0x2D,
    GIRDER_RADIUS_ASSIST = 0x2E,
    PETROL_TURN_DECAY = 0x2F,
    PETROL_TOUCH_DECAY = 0x31,
    MAX_INGAME_FIRES = 0x32,
    MAX_SPEED = 0x34,
    MAX_ROPE_SPEED = 0x38,
    MAX_JETPACK_SPEED = 0x3C,
    SPEED = 0x40,
    INDIAN_ROPE_GLITCH = 0x44,
    HERD_DOUBLING_GLITCH = 0x45,
    JET_PACK_BUNGEE_GLITCH = 0x46,
    ANGLE_CHEAT_GLITCH = 0x47,
    GLIDE_GLITCH = 0x48,
    SKIP_WALKING = 0x49,
    BLOCK_ROOFING = 0x4A,
    FLOATING_WEAPON_GLITCH = 0x4B,
    RUBBERWORM_BOUNCINESS = 0x4C,
    RUBBERWORM_AIR_VISCOSITY = 0x50,
    RUBBERWORM_AIR_VISCOSITY_WORMS = 0x54,
    RUBBERWORM_WIND_INFLUENCE = 0x55,
    RUBBERWORM_WIND_INFLUENCE_WORMS = 0x59,
    RUBBERWORM_GRAVITY_TYPE = 0x5A,
    RUBBERWORM_GRAVITY_STRENGTH = 0x5B,
    RUBBERWORM_CRATE_RATE = 0x5F,
    RUBBERWORM_CRATE_SHOWER = 0x60,
    RUBBERWORM_ANTI_SINK = 0x61,
    RUBBERWORM_REMEMBER_WEAPONS = 0x62,
    RUBBERWORM_FUSE_EX = 0x63,
    RUBBERWORM_ANTI_LOCK_AIM = 0x64,
    TERRAIN_OVERLAP_PHASING_GLITCH = 0x65,
    FRACTIONAL_ROUND_TIMER = 0x66,
    AUTOMATIC_END_TURN_RETREAT = 0x67,
    HEALTH_CRATES_CURE_POISON = 0x68,
    RUBBERWORM_KAOS_MOD = 0x69,
    SHEEP_HEAVEN_BITMASK = 0x6A,
    CONSERVE_INSTANT_UTILITIES = 0x6B,
    EXPEDITE_INSTANT_UTILITIES = 0x6C,
    DOUBLE_TIME_STACK_LIMIT = 0x6D,
};

struct SchemeWeaponSettings {
    std::int8_t ammo = 0;   // 10: unlimited
    std::int8_t power = 0;  // an index into five strengths, 2 = 100 %; the jet pack's fuel from 5
    std::int8_t delay = 0;  // turns
    std::uint8_t crate_probability = 0;

    friend bool operator==(const SchemeWeaponSettings&, const SchemeWeaponSettings&) = default;
};

// The 402 bytes of the active scheme; the bytes are the truth, the
// accessors read them.
struct SchemeBody {
    std::array<std::uint8_t, SCHEME_BODY_SIZE> bytes{};

    [[nodiscard]] std::uint8_t option(SchemeOption option) const;
    [[nodiscard]] SchemeWeaponSettings weapon(SchemeWeapon weapon) const;
    [[nodiscard]] SchemeWeaponSettings super_weapon(SchemeSuperWeapon weapon) const;
    [[nodiscard]] std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended() const;
    // The option at its width and signedness.
    [[nodiscard]] std::int64_t extended_value(ExtendedOption option) const;

    friend bool operator==(const SchemeBody&, const SchemeBody&) = default;
};

// The extended options every v1 and v2 scheme gets.
[[nodiscard]] std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> default_extended_options();

// The first extended option out of its range.
[[nodiscard]] std::optional<ExtendedOption> first_invalid_extended_option(
    std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended);

struct SchemeClassification {
    SchemeVersion version = SchemeVersion::V1;
    std::size_t extended_length = 0;  // V3: the extended bytes up to the last that differs from the default
};

// The smallest version that loses nothing, looking at the extended options,
// then the super weapons' ammo, delay and crate (their power is not looked
// at, so it can be lost), as a replay's scheme is written.
[[nodiscard]] SchemeClassification classify_scheme(const SchemeBody& body);

// The file, which is also a replay's scheme blob.
[[nodiscard]] std::vector<std::uint8_t> write_scheme(const SchemeBody& body);

// A power at or above WA.exe's limit for weapon 0-38
// (SCHEME_WARNING_POWERLEVELS; the load still succeeds).
[[nodiscard]] bool has_nonstandard_powers(const SchemeBody& body);

enum class SchemeError : std::uint8_t {
    TRUNCATED_HEADER,          // under 5 bytes (SCHEME_ERROR_HEADERREADERROR)
    BAD_MAGIC,                 // not "SCHM" (SCHEME_ERROR_BADHEADER)
    UNKNOWN_VERSION,           // not 1, 2 or 3 (SCHEME_ERROR_UNKNOWNVERSION)
    TRUNCATED_BODY,            // v1 under 216, v2 or v3 under 292 body bytes (SCHEME_ERROR_FILEREADERROR;
                               // the game fills the rest of a v3 of 1-291 bytes with unset bytes)
    INVALID_EXTENDED_OPTIONS,  // SCHEME_ERROR_INVALIDDATA: an extended option out of its range
    TRAILING_BYTES,            // more than the version holds (SCHEME_ERROR_INVALIDDATA, after WA.exe has
                               // already taken the body)
};

struct SchemeFailure {
    SchemeError error = SchemeError::TRUNCATED_HEADER;
    std::optional<ExtendedOption> option;  // for INVALID_EXTENDED_OPTIONS
};

struct SchemeReadOptions {
    // Options\ImportRubberWorm (WA.exe's default 2: on).
    bool import_rubberworm = true;
};

struct LoadedScheme {
    SchemeVersion file_version = SchemeVersion::V1;
    SchemeBody body;
    bool rubberworm_imported = false;  // the flag the game's scheme load reports
    bool nonstandard_powers = false;
};

// A .wsc file's bytes as the game loads them, with WA.exe's RubberWorm
// import (settings hidden in the super weapons' crate bytes become extended
// options).
[[nodiscard]] std::expected<LoadedScheme, SchemeFailure> read_scheme(std::span<const std::uint8_t> file,
                                                                     SchemeReadOptions options = {});

// The name WA.exe shows for a scheme file: after the last backslash, less
// the last four characters.
[[nodiscard]] std::string scheme_name_from_path(std::string_view path);

struct BuiltinScheme {
    std::int32_t index = 0;          // 1-17
    std::uint16_t resource_id = 0;   // SCHEMES resource
    std::string_view name_key;       // language key of its name
    std::uint8_t export_number = 0;  // "{{NN}} name.wsc" the game exports it as; 0 for none
};

inline constexpr std::size_t BUILTIN_SCHEME_COUNT = 17;

// The 17 built-in schemes, by their resource ids.
[[nodiscard]] std::span<const BuiltinScheme> builtin_schemes();
// The built-in the game uses for `index`: index 2 (Intermediate) outside 1-17.
[[nodiscard]] const BuiltinScheme& builtin_scheme(std::int32_t index);
// Whether `file` can be a built-in: "SCHM" and a whole version 1 or 2 body,
// as the game's own built-ins are (the game takes any version 1 or 2 file).
[[nodiscard]] bool is_builtin_scheme_file(std::span<const std::uint8_t> file);
// Built-in `index` from its scheme file, as the game loads it: the body with
// the super weapons cleared, the extended options defaulted and, except for
// index 17, the utilities (weapons 39-44) cleared.
[[nodiscard]] SchemeBody builtin_scheme_body(std::span<const std::uint8_t> file, std::int32_t index);

// The active scheme the game assembles from a replay's scheme block: the
// built-in of `builtins` that `builtin` names when it is 0 or more, then the block's bytes
// over it. A version 1 or 2 block without a built-in gets cleared super
// weapons (version 1) and the default extended options; a version 3 block
// always starts from the default extended options. `data` is the block
// after its version byte: 0xD8 bytes for version 1, 0x124 for version 2,
// 0x125 to 0x192 for version 3 (wh::protocol::wagame::parse_header checks
// the sizes).
[[nodiscard]] SchemeBody scheme_from_replay(const BuiltinSchemes& builtins, std::optional<std::int8_t> builtin,
                                            SchemeVersion version, std::span<const std::uint8_t> data);

}  // namespace wh::assets
