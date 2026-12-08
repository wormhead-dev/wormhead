// SPDX-License-Identifier: GPL-3.0-or-later
// Schemes: the .wsc reader with its RubberWorm import, the writer, the
// version a replay's scheme gets, the extended options' ranges, the
// non-standard powers and the built-in schemes.
#include <wh/assets/game_files/scheme.hh>

#include <byte_stream.hh>
#include <game_files/scheme_data.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/ids/version_mode.hh>

#include <algorithm>
#include <array>
#include <cstdint>
#include <ranges>
#include <span>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::size_t HEADER_SIZE = 5;
constexpr std::size_t V1_BODY_SIZE = 0xD8;
constexpr std::size_t V2_BODY_SIZE = 0x124;
constexpr std::size_t UTILITIES_OFFSET = 0xC0;  // weapons 39-44
constexpr std::size_t UTILITIES_SIZE = 0x18;
constexpr std::size_t WEAPON_SIZE = 4;
constexpr std::size_t POWER_CHECKED_WEAPONS = 39;
constexpr std::size_t V1_TRAILING_EXCEPTION = 0x129;  // a v1 file of exactly 297 bytes is accepted
constexpr std::int32_t FULL_WORMAGE = 17;            // keeps its utilities
constexpr std::int32_t DEFAULT_BUILTIN = 2;

enum class Rule : std::uint8_t {
    NONE,
    RANGE,  // low <= value <= high
    BOOL,   // 0 or 1
    TRI,    // 0, 1 or 0x80
    SIGNED_BOOL,  // 0 or 0xFF
};

struct ExtendedField {
    ExtendedOption option;
    std::uint8_t size;
    bool is_signed;
    Rule rule;
    std::int64_t low = 0;
    std::int64_t high = 0;
};

// clang-format off
// Widths from the editor's list, rules from the game's range checks.
constexpr std::array<ExtendedField, 74> EXTENDED_FIELDS{{
    {ExtendedOption::DATA_VERSION, 4, false, Rule::RANGE, 0, 0},
    {ExtendedOption::CONSTANT_WIND, 1, false, Rule::NONE},
    {ExtendedOption::WIND_VALUE, 2, true, Rule::NONE},
    {ExtendedOption::WIND_BIAS, 1, false, Rule::NONE},
    {ExtendedOption::GRAVITY, 4, false, Rule::RANGE, 1, 0xC80000},
    {ExtendedOption::TERRAIN_FRICTION, 4, false, Rule::RANGE, 0, 0x28CCC},
    {ExtendedOption::ROPE_PUSHES_WORM, 1, false, Rule::NONE},
    {ExtendedOption::BLOOD_LEVEL, 1, false, Rule::NONE},
    {ExtendedOption::UNRESTRICT_ROPE, 1, false, Rule::BOOL},
    {ExtendedOption::PLACE_WORMS_BY_ALLY, 1, false, Rule::BOOL},
    {ExtendedOption::NO_CRATE_PROBABILITY, 1, false, Rule::NONE},
    {ExtendedOption::MAX_CRATE_DROPS, 2, false, Rule::NONE},
    {ExtendedOption::SUDDEN_DEATH_DISABLES_SELECT, 1, false, Rule::BOOL},
    {ExtendedOption::SUDDEN_DEATH_WORM_DAMAGE, 1, false, Rule::NONE},
    {ExtendedOption::PHASED_WORM_FRIENDS, 1, false, Rule::RANGE, 0, 3},
    {ExtendedOption::PHASED_WORM_ENEMIES, 1, false, Rule::RANGE, 0, 3},
    {ExtendedOption::CIRCULAR_AIM, 1, false, Rule::BOOL},
    {ExtendedOption::ANTI_LOCK_AIM, 1, false, Rule::BOOL},
    {ExtendedOption::ANTI_LOCK_POWER, 1, false, Rule::BOOL},
    {ExtendedOption::ADVANCE_WORM_DOESNT_END_HOT_SEAT, 1, false, Rule::BOOL},
    {ExtendedOption::ADVANCE_WORM_ANY_TIME, 1, false, Rule::BOOL},
    {ExtendedOption::BATTY_ROPE, 1, false, Rule::BOOL},
    {ExtendedOption::ROPE_ROLL_DROPS, 1, false, Rule::RANGE, 0, 2},
    {ExtendedOption::X_IMPACT_EFFECT, 1, false, Rule::SIGNED_BOOL},
    {ExtendedOption::KEEP_CONTROL_AFTER_BUMPING_HEAD, 1, false, Rule::BOOL},
    {ExtendedOption::KEEP_CONTROL_AFTER_SKIMMING, 1, false, Rule::RANGE, 0, 2},
    {ExtendedOption::FALL_DAMAGE_AFTER_EXPLOSIONS, 1, false, Rule::BOOL},
    {ExtendedOption::EXPLOSIONS_PUSH_ALL_OBJECTS, 1, false, Rule::TRI},
    {ExtendedOption::UNDETERMINED_CRATES, 1, false, Rule::TRI},
    {ExtendedOption::UNDETERMINED_FUSES, 1, false, Rule::TRI},
    {ExtendedOption::PAUSE_TIMER_WHILE_FIRING, 1, false, Rule::BOOL},
    {ExtendedOption::LOSS_OF_CONTROL_DOESNT_END_TURN, 1, false, Rule::BOOL},
    {ExtendedOption::WEAPONS_DONT_END_TURN, 1, false, Rule::BOOL},
    {ExtendedOption::WEAPONS_DONT_END_TURN_ALL_WEAPONS, 1, false, Rule::BOOL},
    {ExtendedOption::PNEUMATIC_DRILL_MODIFICATION, 1, false, Rule::TRI},
    {ExtendedOption::GIRDER_RADIUS_ASSIST, 1, false, Rule::BOOL},
    {ExtendedOption::PETROL_TURN_DECAY, 2, false, Rule::NONE},
    {ExtendedOption::PETROL_TOUCH_DECAY, 1, false, Rule::RANGE, 1, 255},
    {ExtendedOption::MAX_INGAME_FIRES, 2, false, Rule::RANGE, 1, 0xFFFF},
    {ExtendedOption::MAX_SPEED, 4, false, Rule::RANGE, 0, 0x7FFFFFFF},
    {ExtendedOption::MAX_ROPE_SPEED, 4, false, Rule::RANGE, 0, 0x7FFFFFFF},
    {ExtendedOption::MAX_JETPACK_SPEED, 4, false, Rule::RANGE, 0, 0x7FFFFFFF},
    {ExtendedOption::SPEED, 4, false, Rule::RANGE, 0x1000, 0x800000},
    {ExtendedOption::INDIAN_ROPE_GLITCH, 1, false, Rule::TRI},
    {ExtendedOption::HERD_DOUBLING_GLITCH, 1, false, Rule::TRI},
    {ExtendedOption::JET_PACK_BUNGEE_GLITCH, 1, false, Rule::BOOL},
    {ExtendedOption::ANGLE_CHEAT_GLITCH, 1, false, Rule::BOOL},
    {ExtendedOption::GLIDE_GLITCH, 1, false, Rule::BOOL},
    {ExtendedOption::SKIP_WALKING, 1, true, Rule::RANGE, -1, 1},
    {ExtendedOption::BLOCK_ROOFING, 1, false, Rule::RANGE, 0, 2},
    {ExtendedOption::FLOATING_WEAPON_GLITCH, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_BOUNCINESS, 4, false, Rule::RANGE, 0, 0x10000},
    {ExtendedOption::RUBBERWORM_AIR_VISCOSITY, 4, false, Rule::RANGE, 0, 0x4000},
    {ExtendedOption::RUBBERWORM_AIR_VISCOSITY_WORMS, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_WIND_INFLUENCE, 4, false, Rule::RANGE, 0, 0x10000},
    {ExtendedOption::RUBBERWORM_WIND_INFLUENCE_WORMS, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_GRAVITY_TYPE, 1, false, Rule::RANGE, 0, 3},
    {ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH, 4, true, Rule::RANGE, -0x40000000, 0x40000000},
    {ExtendedOption::RUBBERWORM_CRATE_RATE, 1, false, Rule::NONE},
    {ExtendedOption::RUBBERWORM_CRATE_SHOWER, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_ANTI_SINK, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_REMEMBER_WEAPONS, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_FUSE_EX, 1, false, Rule::BOOL},
    {ExtendedOption::RUBBERWORM_ANTI_LOCK_AIM, 1, false, Rule::BOOL},
    {ExtendedOption::TERRAIN_OVERLAP_PHASING_GLITCH, 1, false, Rule::TRI},
    {ExtendedOption::FRACTIONAL_ROUND_TIMER, 1, false, Rule::BOOL},
    {ExtendedOption::AUTOMATIC_END_TURN_RETREAT, 1, false, Rule::BOOL},
    {ExtendedOption::HEALTH_CRATES_CURE_POISON, 1, true, Rule::RANGE, -1, 2},
    {ExtendedOption::RUBBERWORM_KAOS_MOD, 1, false, Rule::RANGE, 0, 5},
    {ExtendedOption::SHEEP_HEAVEN_BITMASK, 1, false, Rule::RANGE, 1, 7},
    {ExtendedOption::CONSERVE_INSTANT_UTILITIES, 1, false, Rule::BOOL},
    {ExtendedOption::EXPEDITE_INSTANT_UTILITIES, 1, false, Rule::BOOL},
    {ExtendedOption::DOUBLE_TIME_STACK_LIMIT, 1, false, Rule::NONE},
}};

// The built-in schemes' resource ids and their export numbers (resource
// 10050 + NN).
constexpr std::array<BuiltinScheme, BUILTIN_SCHEME_COUNT> BUILTINS{{
    {1, 10051, "SCHM_BEGINNER", 1},
    {2, 10052, "SCHM_DEFAULT", 2},
    {3, 10053, "SCHM_ADVANCED", 3},
    {4, 285, "SCHM_DEFAULT", 0},
    {5, 286, "SCHM_DEFAULT", 0},
    {6, 10057, "SCHM_ARTILLERY", 7},
    {7, 10055, "SCHM_CLASSIC", 5},
    {8, 10061, "SCHM_ARMAGEDDON", 11},
    {9, 10060, "SCHM_DARKSIDE", 10},
    {10, 334, "SCHM_DEFAULT", 0},
    {11, 10056, "SCHM_RETRO", 6},
    {12, 336, "SCHM_DEFAULT", 0},
    {13, 10059, "SCHM_STRATEGIC", 9},
    {14, 10058, "SCHM_SUDDENSINKING", 8},
    {15, 10054, "SCHM_TOURNAMENT", 4},
    {16, 10062, "SCHM_BLASTZONE", 12},
    {17, 10063, "SCHM_FULL", 13},
}};
// clang-format on

std::int64_t field_value(std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended, const ExtendedField& field) {
    std::uint32_t raw = 0;
    const auto offset = static_cast<std::size_t>(std::to_underlying(field.option));

    for (std::size_t index = field.size; index-- > 0;) {
        raw = (raw << 8) | extended[offset + index];
    }

    if (!field.is_signed) {
        return raw;
    }

    // The sign bit of a field of 1 to 4 bytes.
    constexpr std::array<std::uint32_t, 5> SIGN_BITS{0, 0x80, 0x8000, 0x800000, 0x80000000};
    const std::uint32_t sign = SIGN_BITS.at(field.size);
    return static_cast<std::int64_t>(raw ^ sign) - static_cast<std::int64_t>(sign);
}

bool valid(const ExtendedField& field, std::int64_t value) {
    switch (field.rule) {
    case Rule::RANGE:
        return value >= field.low && value <= field.high;
    case Rule::BOOL:
        return value == 0 || value == 1;
    case Rule::TRI:
        return value == 0 || value == 1 || value == 0x80;
    case Rule::SIGNED_BOOL:
        return value == 0 || value == 0xFF;
    default:  // Rule::NONE
        return true;
    }
}

SchemeWeaponSettings weapon_at(const SchemeBody& body, std::size_t offset) {
    return {.ammo = static_cast<std::int8_t>(body.bytes[offset]),
            .power = static_cast<std::int8_t>(body.bytes[offset + 1]),
            .delay = static_cast<std::int8_t>(body.bytes[offset + 2]),
            .crate_probability = body.bytes[offset + 3]};
}

// A RubberWorm flag bit and the extended option it sets.
struct BitOption {
    unsigned bit;
    ExtendedOption option;
};

// The 110 extended bytes of a body, written in place.
class Extended {
public:
    explicit Extended(SchemeBody& body)
        : bytes_(std::span(body.bytes).subspan<SCHEME_EXTENDED_OFFSET, SCHEME_EXTENDED_SIZE>()) {}

    [[nodiscard]] std::uint8_t u8(ExtendedOption option) const { return bytes_[at(option)]; }

    [[nodiscard]] std::uint32_t u32(ExtendedOption option) const {
        const std::size_t offset = at(option);
        return static_cast<std::uint32_t>(bytes_[offset]) | (static_cast<std::uint32_t>(bytes_[offset + 1]) << 8) |
               (static_cast<std::uint32_t>(bytes_[offset + 2]) << 16) |
               (static_cast<std::uint32_t>(bytes_[offset + 3]) << 24);
    }

    void set(ExtendedOption option, std::uint8_t value) { bytes_[at(option)] = value; }

    void set16(ExtendedOption option, std::uint32_t value) { put16(at(option), value); }

    void set32(ExtendedOption option, std::uint32_t value) {
        const std::size_t offset = at(option);
        put16(offset, value);
        put16(offset + 2, value >> 16);
    }

    void add(ExtendedOption option, std::uint8_t amount) {
        bytes_[at(option)] = static_cast<std::uint8_t>(bytes_[at(option)] + amount);
    }

    void add32(ExtendedOption option, std::uint32_t amount) { set32(option, u32(option) + amount); }

private:
    [[nodiscard]] static std::size_t at(ExtendedOption option) { return std::to_underlying(option); }

    void put16(std::size_t offset, std::uint32_t value) {
        bytes_[offset] = static_cast<std::uint8_t>(value);
        bytes_[offset + 1] = static_cast<std::uint8_t>(value >> 8);
    }

    std::span<std::uint8_t, SCHEME_EXTENDED_SIZE> bytes_;
};

// The RubberWorm import: settings RubberWorm hides in the super weapons'
// crate bytes become extended options, then a version override (the super
// weapons 0 and 10) applies what that logic version changes
// (wh/ids/version_mode.hh). Returns whether the game reports the scheme as
// imported: a change, or RubberWorm's flag 8.
bool import_rubberworm(SchemeBody& body) {
    const auto crate = [&](std::size_t weapon) -> std::uint8_t& {
        return body.bytes[SCHEME_SUPER_WEAPONS_OFFSET + WEAPON_SIZE * weapon + 3];
    };
    Extended extended(body);
    bool changed = false;
    const auto mark = [&] { changed = true; };

    if (const std::uint8_t value = crate(1); value != 0) {
        mark();
        extended.set(ExtendedOption::ROPE_PUSHES_WORM, value == 0xFF ? std::uint8_t{0xFE} : value);
    }

    if ((crate(13) & 1u) != 0) {
        mark();
        extended.set(ExtendedOption::ADVANCE_WORM_ANY_TIME, 1);
    }

    if ((crate(12) & 0x80u) != 0) {
        mark();
        extended.set(ExtendedOption::RUBBERWORM_FUSE_EX, 1);
    }

    if (const std::uint8_t value = crate(2); value != 0) {
        mark();
        extended.set32(ExtendedOption::MAX_ROPE_SPEED, value == 0xFF ? 0u : static_cast<std::uint32_t>(value) << 16);
    }

    constexpr std::array<BitOption, 4> BIT_OPTIONS{{{8u, ExtendedOption::WEAPONS_DONT_END_TURN_ALL_WEAPONS},
                                                    {4u, ExtendedOption::ANTI_LOCK_POWER},
                                                    {2u, ExtendedOption::CIRCULAR_AIM},
                                                    {1u, ExtendedOption::RUBBERWORM_ANTI_LOCK_AIM}}};

    for (const auto& [bit, option] : BIT_OPTIONS) {
        if ((crate(4) & bit) != 0) {
            mark();
            extended.set(option, 1);
        }
    }

    constexpr std::array<BitOption, 2> FLAG_OPTIONS{
        {{0x40u, ExtendedOption::RUBBERWORM_REMEMBER_WEAPONS}, {0x20u, ExtendedOption::EXPLOSIONS_PUSH_ALL_OBJECTS}}};

    for (const auto& [bit, option] : FLAG_OPTIONS) {
        if ((crate(12) & bit) != 0) {
            mark();
            extended.set(option, 1);
        }
    }

    if (const std::uint8_t value = crate(5); value != 0) {
        mark();
        extended.set16(ExtendedOption::MAX_INGAME_FIRES, value * 100u);
    }

    if (const std::uint8_t value = crate(4); (value & 0x10u) != 0) {
        mark();
        extended.set(ExtendedOption::RUBBERWORM_KAOS_MOD, static_cast<std::uint8_t>((value >> 5) + 1));
    }

    if (const std::uint8_t value = crate(17); value != 0) {
        mark();

        if (value < 0x80) {
            const auto step = static_cast<std::uint8_t>((value & 0x40u) != 0 ? (value | 0x80u) + 1 : value & 0x3Fu);
            const auto signed_step = static_cast<std::int32_t>(static_cast<std::int8_t>(step));
            extended.set(ExtendedOption::RUBBERWORM_GRAVITY_TYPE, 1);
            extended.set32(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH,
                           static_cast<std::uint32_t>((signed_step * 0x4000 + (signed_step >= 0 ? 1 : -1)) / 3));
        } else {
            const std::int32_t delta = (value & 0x20u) != 0
                                           ? static_cast<std::int8_t>(static_cast<std::uint8_t>(value | 0xE0u))
                                           : static_cast<std::int32_t>(value & 0x1Fu);

            if ((value & 0x40u) != 0) {
                extended.set(ExtendedOption::RUBBERWORM_GRAVITY_TYPE, 3);
                extended.set32(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH,
                               static_cast<std::uint32_t>(delta * 0xC0000));
            } else {
                extended.set(ExtendedOption::RUBBERWORM_GRAVITY_TYPE, 2);
                extended.set32(ExtendedOption::RUBBERWORM_GRAVITY_STRENGTH, static_cast<std::uint32_t>(delta * 0x2000));
            }
        }
    }

    if ((crate(12) & 0x10u) != 0) {
        mark();
        extended.set(ExtendedOption::RUBBERWORM_CRATE_SHOWER, 1);
    }

    if (const std::uint8_t value = crate(18); value != 0) {
        mark();
        extended.set32(ExtendedOption::RUBBERWORM_BOUNCINESS, (value * 0x10101u + 1) >> 8);
    }

    if (const std::uint8_t value = crate(14); value != 0) {
        extended.set32(ExtendedOption::RUBBERWORM_AIR_VISCOSITY,
                       static_cast<std::uint32_t>((std::uint64_t{value} << 16) * 0x2AD5802Bu >> 40));
        mark();
        extended.set(ExtendedOption::RUBBERWORM_AIR_VISCOSITY_WORMS, static_cast<std::uint8_t>(value & 1u));
    }

    if (const std::uint8_t value = crate(15); value != 0) {
        extended.set32(ExtendedOption::RUBBERWORM_WIND_INFLUENCE, (value * 0x10101u + 1) >> 8);
        mark();
        extended.set(ExtendedOption::RUBBERWORM_WIND_INFLUENCE_WORMS, static_cast<std::uint8_t>(value & 1u));
    }

    if (crate(16) != 0) {
        mark();
        extended.set(ExtendedOption::RUBBERWORM_ANTI_SINK, 1);
    }

    if (const std::uint8_t value = crate(8); value != 0) {
        mark();
        extended.set16(ExtendedOption::MAX_CRATE_DROPS, value);
    }

    if (const std::uint8_t value = crate(11); value != 0) {
        mark();
        extended.set32(ExtendedOption::TERRAIN_FRICTION,
                       static_cast<std::uint32_t>((std::uint64_t{value} << 16) * 0x51EB851Fu >> 37));
    }

    if (const std::uint8_t value = crate(9); value != 0) {
        mark();
        extended.set(ExtendedOption::RUBBERWORM_CRATE_RATE, value);
    }

    const std::uint8_t flags = crate(12);
    if ((flags & 1u) != 0) {
        mark();
        extended.set(ExtendedOption::WEAPONS_DONT_END_TURN, 1);
    }

    if ((flags & 2u) != 0) {
        mark();
        extended.set(ExtendedOption::LOSS_OF_CONTROL_DOESNT_END_TURN, 1);
    }

    if ((flags & 4u) != 0) {
        mark();
        extended.set(ExtendedOption::PAUSE_TIMER_WHILE_FIRING, 0);
    }

    bool imported = true;

    if ((flags & 8u) != 0) {
        extended.set(ExtendedOption::UNRESTRICT_ROPE, 1);  // forces the report without counting as a change
    } else if (!changed) {
        imported = false;
    }

    crate(13) = static_cast<std::uint8_t>(crate(13) & 0xFEu);

    for (const std::size_t weapon : {1u, 12u, 2u, 4u, 5u, 17u, 18u, 14u, 15u, 16u, 8u, 11u, 9u}) {
        crate(weapon) = 0;
    }

    // The version override.
    const unsigned version = crate(10) | (static_cast<unsigned>(crate(0)) << 8);
    if (version < 1 || version > 300) {
        return imported;
    }

    const std::uint8_t rope_pushes = extended.u8(ExtendedOption::ROPE_PUSHES_WORM);
    const ids::VersionMode mode = ids::version_mode(static_cast<std::int32_t>(version));
    bool apply = true;
    using enum ids::VersionMode;
    switch (mode) {
    case ROPE_PUSH_BATTY_ROPE_3:
    case ROPE_PUSH_BATTY_ROPE_5:
    case ROPE_PUSH_BATTY_ROPE_6:
    case ROPE_PUSH_BATTY_ROPE_7:
    case ROPE_PUSH_BATTY_ROPE_8:
    case ROPE_PUSH_BATTY_ROPE_9:
        extended.set(ExtendedOption::ROPE_PUSHES_WORM, 100);
        [[fallthrough]];
    case BATTY_ROPE_1:
    case BATTY_ROPE_2:
        extended.set(ExtendedOption::BATTY_ROPE, ids::batty_rope(mode));
        break;
    case ONE_AND_A_HALF_SPEED:
        extended.set32(ExtendedOption::SPEED, 0x18000);
        break;
    case RUBBERWORM_FASTER_ROPE_6:
    case RUBBERWORM_FASTER_ROPE_7:
    case RUBBERWORM_FASTER_ROPE_8:
    case RUBBERWORM_FASTER_ROPE_9:
        extended.add(ExtendedOption::GIRDER_RADIUS_ASSIST, 1);
        [[fallthrough]];
    case RUBBERWORM_FASTER_ROPE:
        extended.add32(ExtendedOption::MAX_SPEED, 0xFFC00000u);
        [[fallthrough]];
    case RUBBERWORM_FASTER:
        extended.add(ExtendedOption::GIRDER_RADIUS_ASSIST, 0xFF);
        extended.add32(ExtendedOption::MAX_SPEED, 0x400000u);
        extended.add32(ExtendedOption::MAX_ROPE_SPEED, 0x200000u);
        extended.add32(ExtendedOption::MAX_JETPACK_SPEED, 0x50000u);
        extended.set(ExtendedOption::CIRCULAR_AIM, 1);
        extended.set(ExtendedOption::ANTI_LOCK_POWER, 1);
        [[fallthrough]];
    case RUBBERWORM_SLOWER:
        extended.add32(ExtendedOption::MAX_SPEED, 0xFFE00000u);
        extended.add32(ExtendedOption::MAX_ROPE_SPEED, 0xFFF00000u);
        [[fallthrough]];
    case RUBBERWORM_BATTY_ROPE:
        extended.add(ExtendedOption::ROPE_ROLL_DROPS, 1);
        extended.set(ExtendedOption::BATTY_ROPE, ids::batty_rope(mode));
        extended.set(ExtendedOption::X_IMPACT_EFFECT, 0xFF);
        [[fallthrough]];
    case RUBBERWORM:
        extended.add(ExtendedOption::GIRDER_RADIUS_ASSIST, 1);
        extended.add(ExtendedOption::ROPE_ROLL_DROPS, 1);
        extended.set(ExtendedOption::ROPE_PUSHES_WORM, 100);

        for (const ExtendedOption option :
             {ExtendedOption::KEEP_CONTROL_AFTER_BUMPING_HEAD, ExtendedOption::KEEP_CONTROL_AFTER_SKIMMING,
              ExtendedOption::FALL_DAMAGE_AFTER_EXPLOSIONS, ExtendedOption::SKIP_WALKING,
              ExtendedOption::ADVANCE_WORM_DOESNT_END_HOT_SEAT, ExtendedOption::INDIAN_ROPE_GLITCH}) {
            extended.set(option, 1);
        }

        break;
    case PHASING_2:
        extended.set(ExtendedOption::PHASED_WORM_FRIENDS, 2);
        extended.set(ExtendedOption::PHASED_WORM_ENEMIES, 2);
        extended.set(ExtendedOption::ADVANCE_WORM_DOESNT_END_HOT_SEAT, 1);
        break;
    case PHASING_1:
        extended.set(ExtendedOption::PHASED_WORM_FRIENDS, 1);
        extended.set(ExtendedOption::PHASED_WORM_ENEMIES, 1);
        extended.set(ExtendedOption::ADVANCE_WORM_DOESNT_END_HOT_SEAT, 1);
        break;
    case ENEMY_PHASING_3:
        extended.set(ExtendedOption::PHASED_WORM_ENEMIES, 3);
        extended.set(ExtendedOption::ADVANCE_WORM_DOESNT_END_HOT_SEAT, 1);
        break;
    default:
        apply = imported;
        break;
    }

    if (!apply) {
        return imported;
    }

    extended.set(ExtendedOption::ROPE_PUSHES_WORM, rope_pushes);
    extended.set(ExtendedOption::BATTY_ROPE,
                 extended.u8(ExtendedOption::BATTY_ROPE) != 0 ? std::uint8_t{1} : std::uint8_t{0});
    crate(10) = 0;
    crate(0) = 0;
    return true;
}

void set_defaults(SchemeBody& body) {
    std::ranges::copy(scheme_data::extended_defaults(), std::span(body.bytes).subspan(SCHEME_EXTENDED_OFFSET).begin());
}

}  // namespace

std::uint8_t SchemeBody::option(SchemeOption option) const { return bytes[std::to_underlying(option)]; }

namespace {

using ids::Weapon;

// The scheme's weapons' kinds, in scheme order.
constexpr std::array<Weapon, SCHEME_WEAPON_COUNT> WEAPON_KINDS{
    Weapon::BAZOOKA,      Weapon::HOMING_MISSILE, Weapon::MORTAR,          Weapon::GRENADE,      Weapon::CLUSTER_BOMB,
    Weapon::SKUNK,        Weapon::PETROL_BOMB,    Weapon::BANANA_BOMB,     Weapon::HANDGUN,      Weapon::SHOTGUN,
    Weapon::UZI,          Weapon::MINIGUN,        Weapon::LONGBOW,         Weapon::AIR_STRIKE,   Weapon::NAPALM_STRIKE,
    Weapon::MINE,         Weapon::FIRE_PUNCH,     Weapon::DRAGON_BALL,     Weapon::KAMIKAZE,     Weapon::PROD,
    Weapon::AXE,          Weapon::BLOW_TORCH,     Weapon::PNEUMATIC_DRILL, Weapon::GIRDER,       Weapon::NINJA_ROPE,
    Weapon::PARACHUTE,    Weapon::BUNGEE,         Weapon::TELEPORT,        Weapon::DYNAMITE,     Weapon::SHEEP,
    Weapon::BASEBALL_BAT, Weapon::FLAME_THROWER,  Weapon::HOMING_PIGEON,   Weapon::MAD_COW,      Weapon::HOLY_GRENADE,
    Weapon::OLD_WOMAN,    Weapon::SHEEP_LAUNCHER, Weapon::SUPER_SHEEP,     Weapon::MOLE_BOMB,    Weapon::JET_PACK,
    Weapon::LOWGRAVITY,   Weapon::LASERSIGHT,     Weapon::FASTWALK,        Weapon::INVISIBILITY, Weapon::DAMAGEX2,
};

constexpr std::array<Weapon, SCHEME_SUPER_WEAPON_COUNT> SUPER_WEAPON_KINDS{
    Weapon::FREEZE,         Weapon::SUPER_BANANA, Weapon::MINE_STRIKE,   Weapon::BRIDGEKIT,    Weapon::EARTH_QUAKE,
    Weapon::SCALES,         Weapon::MING_VASE,    Weapon::CARPET_BOMB,   Weapon::MAGIC_BULLET, Weapon::NUCLEAR_BOMB,
    Weapon::SELECT_WORM,    Weapon::SALLY_ARMY,   Weapon::MOLE_SQUADRON, Weapon::MB_BOMB,      Weapon::DONKEY,
    Weapon::SUICIDE_BOMBER, Weapon::SHEEP_STRIKE, Weapon::POSTAL_STRIKE, Weapon::ARMAGEDDON,
};

}  // namespace

ids::Weapon weapon_kind(SchemeWeapon weapon) { return WEAPON_KINDS.at(std::to_underlying(weapon)); }

ids::Weapon weapon_kind(SchemeSuperWeapon weapon) { return SUPER_WEAPON_KINDS.at(std::to_underlying(weapon)); }

SchemeWeaponSettings SchemeBody::weapon(SchemeWeapon weapon) const {
    return weapon_at(*this, SCHEME_WEAPONS_OFFSET + WEAPON_SIZE * std::to_underlying(weapon));
}

SchemeWeaponSettings SchemeBody::super_weapon(SchemeSuperWeapon weapon) const {
    return weapon_at(*this, SCHEME_SUPER_WEAPONS_OFFSET + WEAPON_SIZE * std::to_underlying(weapon));
}

std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> SchemeBody::extended() const {
    return std::span(bytes).subspan<SCHEME_EXTENDED_OFFSET, SCHEME_EXTENDED_SIZE>();
}

std::int64_t SchemeBody::extended_value(ExtendedOption option) const {
    const auto field = std::ranges::find(EXTENDED_FIELDS, option, &ExtendedField::option);
    if (field == EXTENDED_FIELDS.end()) {
        return 0;
    }

    return field_value(extended(), *field);
}

std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> default_extended_options() {
    return scheme_data::extended_defaults();
}

std::optional<ExtendedOption> first_invalid_extended_option(
    std::span<const std::uint8_t, SCHEME_EXTENDED_SIZE> extended) {
    for (const ExtendedField& field : EXTENDED_FIELDS) {
        if (!valid(field, field_value(extended, field))) {
            return field.option;
        }
    }

    return std::nullopt;
}

SchemeClassification classify_scheme(const SchemeBody& body) {
    const auto extended = body.extended();
    const auto defaults = scheme_data::extended_defaults();

    for (std::size_t index = SCHEME_EXTENDED_SIZE; index-- > 0;) {
        if (extended[index] != defaults[index]) {
            return {.version = SchemeVersion::V3, .extended_length = index + 1};
        }
    }

    for (std::size_t weapon = 0; weapon < SCHEME_SUPER_WEAPON_COUNT; ++weapon) {
        const std::size_t offset = SCHEME_SUPER_WEAPONS_OFFSET + WEAPON_SIZE * weapon;
        if (body.bytes[offset] != 0 || body.bytes[offset + 2] != 0 || body.bytes[offset + 3] != 0) {
            return {.version = SchemeVersion::V2, .extended_length = 0};
        }
    }

    return {.version = SchemeVersion::V1, .extended_length = 0};
}

std::vector<std::uint8_t> write_scheme(const SchemeBody& body) {
    const SchemeClassification classification = classify_scheme(body);
    std::size_t size = V1_BODY_SIZE;
    if (classification.version == SchemeVersion::V2) {
        size = V2_BODY_SIZE;
    } else if (classification.version == SchemeVersion::V3) {
        size = V2_BODY_SIZE + classification.extended_length;
    }

    std::vector<std::uint8_t> file{0x53, 0x43, 0x48, 0x4D, std::to_underlying(classification.version)};
    const auto kept = std::span(body.bytes).first(size);
    file.insert(file.end(), kept.begin(), kept.end());
    return file;
}

bool has_nonstandard_powers(const SchemeBody& body) {
    const auto limits = scheme_data::power_limits();

    for (std::size_t weapon = 0; weapon < POWER_CHECKED_WEAPONS; ++weapon) {
        if (body.bytes[SCHEME_WEAPONS_OFFSET + WEAPON_SIZE * weapon + 1] >= limits[weapon]) {
            return true;
        }
    }

    return false;
}

std::expected<LoadedScheme, SchemeFailure> read_scheme(std::span<const std::uint8_t> file, SchemeReadOptions options) {
    const auto failure = [](SchemeError error, std::optional<ExtendedOption> option = std::nullopt) {
        return std::unexpected(SchemeFailure{.error = error, .option = option});
    };

    if (file.size() < HEADER_SIZE) {
        return failure(SchemeError::TRUNCATED_HEADER);
    }

    if (u32_at(file, 0).value() != SCHEME_MAGIC) {
        return failure(SchemeError::BAD_MAGIC);
    }

    const auto version = static_cast<SchemeVersion>(file[4]);
    const auto body_bytes = file.subspan(HEADER_SIZE);

    LoadedScheme loaded;
    SchemeBody& body = loaded.body;
    std::size_t consumed = 0;

    switch (version) {
    case SchemeVersion::V1:
        if (body_bytes.size() < V1_BODY_SIZE) {
            return failure(SchemeError::TRUNCATED_BODY);
        }

        consumed = V1_BODY_SIZE;
        set_defaults(body);
        break;
    case SchemeVersion::V2:
        if (body_bytes.size() < V2_BODY_SIZE) {
            return failure(SchemeError::TRUNCATED_BODY);
        }

        consumed = V2_BODY_SIZE;
        set_defaults(body);
        break;
    case SchemeVersion::V3: {
        // The defaults first, then whatever of the body the file holds.
        set_defaults(body);
        consumed = std::min(body_bytes.size(), SCHEME_BODY_SIZE);
        std::ranges::copy(body_bytes.first(consumed), body.bytes.begin());

        if (const auto invalid = first_invalid_extended_option(body.extended())) {
            return failure(SchemeError::INVALID_EXTENDED_OPTIONS, invalid);
        }

        if (consumed < V2_BODY_SIZE) {
            return failure(SchemeError::TRUNCATED_BODY);
        }

        break;
    }
    default:
        return failure(SchemeError::UNKNOWN_VERSION);
    }

    if (version != SchemeVersion::V3) {
        std::ranges::copy(body_bytes.first(consumed), body.bytes.begin());
    }

    loaded.file_version = version;

    if (options.import_rubberworm) {
        loaded.rubberworm_imported = import_rubberworm(body);
    }

    // WA.exe probes for one more byte; only a v1 file of exactly 297 bytes may have one.
    if (body_bytes.size() > consumed && !(version == SchemeVersion::V1 && file.size() == V1_TRAILING_EXCEPTION)) {
        return failure(SchemeError::TRAILING_BYTES);
    }

    loaded.nonstandard_powers = has_nonstandard_powers(body);
    return loaded;
}

std::string scheme_name_from_path(std::string_view path) {
    const std::size_t slash = path.rfind('\\');
    const std::size_t start = slash == std::string_view::npos ? 0 : slash + 1;
    const std::size_t length = path.size() - start;
    return std::string(path.substr(start, length >= 4 ? length - 4 : 0));
}

std::span<const BuiltinScheme> builtin_schemes() { return BUILTINS; }

const BuiltinScheme& builtin_scheme(std::int32_t index) {
    if (index < 1 || index > static_cast<std::int32_t>(BUILTINS.size())) {
        index = DEFAULT_BUILTIN;
    }

    return BUILTINS[static_cast<std::size_t>(index - 1)];
}

bool is_builtin_scheme_file(std::span<const std::uint8_t> file) {
    if (file.size() <= HEADER_SIZE || u32_at(file, 0).value() != SCHEME_MAGIC) {
        return false;
    }

    return (file[4] == 1 && file.size() == HEADER_SIZE + V1_BODY_SIZE) ||
           (file[4] == 2 && file.size() == HEADER_SIZE + V2_BODY_SIZE);
}

SchemeBody builtin_scheme_body(std::span<const std::uint8_t> file, std::int32_t index) {
    // Every built-in is v1 or v2; the game reads the version signed.
    const auto version = static_cast<std::int8_t>(file[4]);
    const std::size_t size = version < 2 ? V1_BODY_SIZE : V2_BODY_SIZE;
    SchemeBody body;
    const auto source = file.subspan(HEADER_SIZE);
    std::ranges::copy(source.first(std::min(size, source.size())), body.bytes.begin());

    if (index != FULL_WORMAGE) {
        std::ranges::fill(std::span(body.bytes).subspan(UTILITIES_OFFSET, UTILITIES_SIZE), std::uint8_t{0});
    }

    std::ranges::fill(std::span(body.bytes)
                          .subspan(SCHEME_SUPER_WEAPONS_OFFSET, SCHEME_EXTENDED_OFFSET - SCHEME_SUPER_WEAPONS_OFFSET),
                      std::uint8_t{0});
    set_defaults(body);
    return body;
}

SchemeBody scheme_from_replay(const BuiltinSchemes& builtins, std::optional<std::int8_t> builtin, SchemeVersion version,
                              std::span<const std::uint8_t> data) {
    SchemeBody body;
    const bool from_builtin = builtin.has_value() && *builtin >= 0;
    if (from_builtin) {
        body = builtins.load(*builtin);
    }

    if (version == SchemeVersion::V3 || !from_builtin) {
        set_defaults(body);
    }

    if (version == SchemeVersion::V1 && !from_builtin) {
        std::ranges::fill(
            std::span(body.bytes)
                .subspan(SCHEME_SUPER_WEAPONS_OFFSET, SCHEME_EXTENDED_OFFSET - SCHEME_SUPER_WEAPONS_OFFSET),
            std::uint8_t{0});
    }

    std::ranges::copy(data.first(std::min(data.size(), body.bytes.size())), body.bytes.begin());
    return body;
}

}  // namespace wh::assets
