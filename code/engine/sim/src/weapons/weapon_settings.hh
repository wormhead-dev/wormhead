// SPDX-License-Identifier: GPL-3.0-or-later
// A weapon's definition from its options on, as each kind of weapon reads it.
// The same words mean different things to different weapons, so each reading
// is its own layout, laid over the definition by weapon_settings().
#pragma once

#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/state/air_strike.hh>
#include <wh/sim/state/mine.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/timed_charge.hh>
#include <wh/sim/state/weapon_def.hh>

#include <array>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace wh::sim {

// What a projectile's construction takes from a weapon: a weapon's own shot,
// a strike's drops, Armageddon's rain, the crate's sheep. A fragment takes the
// same from the shot it scatters from.
struct ShotSet {
    std::int32_t shape;
    std::int32_t fixed_power_percent;  // 0 for a shot whose power is charged
    std::int32_t fuse_ticks;
    ShotConfig first_shot;
    std::array<std::int32_t, 7> fragments;  // the first is a Fragments
    ShotConfig second_shot;
};

static_assert(sizeof(ShotSet) == 0x178);

// ShotSet::fragments by place: the kind and the sound the first shot's launch
// makes, then as a shot's second shots read them (Fragments::SECOND_SHOTS)...
namespace fragment {
inline constexpr std::size_t KIND = 0;  // a Fragments
inline constexpr std::size_t SOUND = 1;
inline constexpr std::size_t COUNT = 2;
inline constexpr std::size_t SPEED_PERCENT = 3;         // of a full launch
inline constexpr std::size_t SPEED_SPREAD_PERCENT = 4;  // drawn off that speed
inline constexpr std::size_t DEGREES = 5;               // negative: away from what the shot hit
inline constexpr std::size_t TURN_DEGREES = 6;          // drawn either way
}  // namespace fragment

// ...or as its fire reads them (Fragments::FIRE).
namespace fire_fragment {
inline constexpr std::size_t FLAMES = 2;  // twice the generations
inline constexpr std::size_t SPREAD_MS = 3;
inline constexpr std::size_t LIFETIME_MS = 4;
inline constexpr std::size_t LASTING = 5;
inline constexpr std::size_t UNKNOWN_6 = 6;
}  // namespace fire_fragment

static_assert(StreamBlock<ShotSet>);

// A charged aimed weapon and a dropped placed one: the launchers, the thrown
// bombs, the sheep and the walkers.
struct LaunchSettings {
    std::int32_t mode;  // FiringMode::CHARGED or PlacingMode::DROPPED
    ShotSet shots;
};

static_assert(StreamBlock<LaunchSettings>);

// Armageddon: its rain's shots start at its options.
struct ArmageddonSettings {
    ShotSet rain;
};

static_assert(StreamBlock<ArmageddonSettings>);

// A mine the worm sets down.
struct PlacedMineSettings {
    std::int32_t mode;  // PlacingMode::SET_DOWN
    MineSettings mine;
};

static_assert(StreamBlock<PlacedMineSettings>);

struct PlacedChargeSettings {
    std::int32_t mode;  // PlacingMode::TIMED_CHARGE
    TimedChargeSettings charge;
};

static_assert(StreamBlock<PlacedChargeSettings>);

// The Flame Thrower: a burst of fires, each thrown as the Petrol Bomb's are.
struct FlameSettings {
    std::int32_t mode;  // FiringMode::STREAM
    std::int32_t burst;
    std::int32_t generations;
    std::int32_t spread_ms;
    std::int32_t lifetime_ms;
    std::int32_t lasting;
};

static_assert(StreamBlock<FlameSettings>);

// The guns: a burst of bullets, each a fan of pellets.
struct GunSettings {
    std::int32_t mode;  // FiringMode::GUNFIRE
    std::int32_t burst;
    std::int32_t burst_delay_ms;  // between the burst's shots
    std::int32_t wobble_degrees;  // the most a shot's aim strays either way
    std::int32_t pellets;
    std::int32_t spread;   // the fan's width in degrees
    std::uint32_t layers;  // the entity lists hit; bit 1 the landscape too
    std::int32_t unknown_1;
    std::int32_t push_percent;
    std::int32_t damage;
    std::int32_t damage_spread;  // percent either way
    BlastKind blast_kind;
    std::int32_t range;  // in pixels
};

static_assert(StreamBlock<GunSettings>);

// The Fire Punch.
struct FirePunchSettings {
    std::int32_t damage;
    std::int32_t degrees;   // the punch's angle
    std::int32_t strength;  // the push's, in tenths
    std::int32_t rise;      // how fast the worm rises, in hundredths of 6 pixels a frame
};

static_assert(StreamBlock<FirePunchSettings>);

// The Prod.
struct ProdSettings {
    std::int32_t damage;
    std::int32_t strength;  // the push's, in tenths
    std::int32_t degrees;   // the push's angle
};

static_assert(StreamBlock<ProdSettings>);

// The Dragon Ball: the ball copies all of these (DragonBallBlock).
struct DragonBallSettings {
    std::int32_t options;
    std::int32_t hit_sound;
    std::int32_t sprite;
    std::int32_t damage;
    std::int32_t degrees;
    std::int32_t strength;
    std::int32_t range_ms;
};

static_assert(StreamBlock<DragonBallSettings>);

// The Kamikaze.
struct KamikazeSettings {
    std::int32_t flight_ms;
    std::int32_t blast_strength;  // its explosion's, where it stops
    std::int32_t sound;           // queued as it sets off
    std::int32_t damage;          // of what it strikes on its way
    std::int32_t strength;        // the push's, in tenths
    std::int32_t degrees;         // the push's angle
};

static_assert(StreamBlock<KamikazeSettings>);

// The Blow Torch and the Pneumatic Drill: how hard and which way they push
// what they meet, and how long they last.
struct ToolSettings {
    std::int32_t damage;
    std::int32_t strength;  // the push's, in tenths
    std::int32_t degrees;   // the push's angle
    std::int32_t tool_ms;   // as the worm's WormBlock::tool_ms counts it
};

static_assert(StreamBlock<ToolSettings>);

// The Nuclear Test.
struct NuclearTestSettings {
    std::int32_t water_rise;  // pixels
    std::int32_t poison;
};

static_assert(StreamBlock<NuclearTestSettings>);

// A weapon's definition from its options on, read as T.
template <StreamBlock T>
[[nodiscard]] T weapon_settings(const WeaponDef& weapon) {
    static_assert(sizeof(T) <= sizeof(WeaponDef) - offsetof(WeaponDef, options));
    T value{};
    std::memcpy(&value, std::as_bytes(std::span(&weapon, 1)).subspan(offsetof(WeaponDef, options)).data(), sizeof(T));
    return value;
}

// Writes T over a weapon's definition from its options on, as the game's few
// writes into its weapon table do.
template <StreamBlock T>
void set_weapon_settings(WeaponDef& weapon, const T& value) {
    static_assert(sizeof(T) <= sizeof(WeaponDef) - offsetof(WeaponDef, options));
    std::memcpy(std::as_writable_bytes(std::span(&weapon, 1)).subspan(offsetof(WeaponDef, options)).data(), &value,
                sizeof(T));
}

// Changes a weapon's definition as T reads it.
template <StreamBlock T, std::invocable<T&> Change>
void change_weapon_settings(WeaponDef& weapon, Change change) {
    T value = weapon_settings<T>(weapon);
    change(value);
    set_weapon_settings(weapon, value);
}

static_assert(sizeof(AirStrikeWeapon) <= sizeof(WeaponDef) - offsetof(WeaponDef, type));

// A targeted weapon's definition from its type on, as its strike keeps it.
[[nodiscard]] inline AirStrikeWeapon strike_settings(const WeaponDef& weapon) {
    AirStrikeWeapon kept{};
    std::memcpy(&kept, std::as_bytes(std::span(&weapon, 1)).subspan(offsetof(WeaponDef, type)).data(), sizeof(kept));
    return kept;
}

// Writes a strike over a targeted weapon's definition from its type on.
inline void set_strike_settings(WeaponDef& weapon, const AirStrikeWeapon& strike) {
    std::memcpy(std::as_writable_bytes(std::span(&weapon, 1)).subspan(offsetof(WeaponDef, type)).data(), &strike,
                sizeof(strike));
}

// Changes a targeted weapon's definition as its strike reads it.
template <std::invocable<AirStrikeWeapon&> Change>
void change_strike_settings(WeaponDef& weapon, Change change) {
    AirStrikeWeapon strike = strike_settings(weapon);
    change(strike);
    set_strike_settings(weapon, strike);
}

// A strike's drops' settings, for the strikes that drop shots and those that
// drop mines.
[[nodiscard]] inline ShotSet drop_shots(const AirStrikeWeapon& strike) {
    static_assert(sizeof(ShotSet) == sizeof(strike.drop_settings));
    return std::bit_cast<ShotSet>(strike.drop_settings);
}

[[nodiscard]] inline MineSettings drop_mines(const AirStrikeWeapon& strike) {
    MineSettings mine{};
    std::memcpy(&mine, strike.drop_settings.data(), sizeof(mine));
    return mine;
}

inline void set_drop_shots(AirStrikeWeapon& strike, const ShotSet& shots) {
    strike.drop_settings = std::bit_cast<decltype(strike.drop_settings)>(shots);
}

inline void set_drop_mines(AirStrikeWeapon& strike, const MineSettings& mine) {
    std::memcpy(strike.drop_settings.data(), &mine, sizeof(mine));
}

// The first of a weapon's two shots, for the weapons that launch projectiles.
[[nodiscard]] inline ShotConfig first_shot_of(const WeaponDef& weapon) {
    return weapon_settings<LaunchSettings>(weapon).shots.first_shot;
}

}  // namespace wh::sim
