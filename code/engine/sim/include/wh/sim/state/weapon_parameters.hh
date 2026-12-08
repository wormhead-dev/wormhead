// SPDX-License-Identifier: GPL-3.0-or-later
// The scheme's weapon parameters (SettingsBlock::weapon_parameters): a record
// per weapon, in the order below, each starting with the same four bytes. A
// word is little-endian, at any place. Bytes no weapon reads are unused_<n>.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// A little-endian 16-bit value.
struct ParameterWord {
    std::uint8_t low;
    std::uint8_t high;

    [[nodiscard]] constexpr std::int32_t value() const { return low | high << 8; }
};

// The four bytes every record starts with.
struct ParameterCommon {
    std::uint8_t drop_weight;    // its weight among the crates' weapons
    std::uint8_t crate_payload;  // its count in a crate
    std::uint8_t kept;
    std::int8_t retreat_seconds;
};

static_assert(sizeof(ParameterCommon) == 4);

// Bazooka.
struct BazookaParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t wind_percent;
};

static_assert(sizeof(BazookaParameters) == 8);

// Homing Missile.
struct HomingMissileParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t unused_1;
    ParameterWord homing_delay_ms;
    ParameterWord homing_left_ms;
};

static_assert(sizeof(HomingMissileParameters) == 12);

// Mortar.
struct MortarParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t wind_percent;
    std::uint8_t fragment_count;
    std::uint8_t unused_1;
    ParameterWord fragment_speed_percent;
    std::uint8_t fragment_turn_degrees;
    std::uint8_t fragment_explosion_size;
};

static_assert(sizeof(MortarParameters) == 14);

// Homing Pigeon.
struct HomingPigeonParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t unused_1;
    ParameterWord homing_delay_ms;
    ParameterWord homing_left_ms;
};

static_assert(sizeof(HomingPigeonParameters) == 12);

// Grenade.
struct GrenadeParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
    std::uint8_t wind_percent;
};

static_assert(sizeof(GrenadeParameters) == 9);

// Cluster Bomb.
struct ClusterBombParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
    std::uint8_t wind_percent;
    std::uint8_t unused_1;
    std::uint8_t fragment_count;
    std::uint8_t unused_2;
    ParameterWord fragment_speed_percent;
    std::uint8_t fragment_turn_degrees;
    std::uint8_t fragment_explosion_size;
};

static_assert(sizeof(ClusterBombParameters) == 16);

// Banana Bomb.
struct BananaBombParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
    std::uint8_t wind_percent;
    std::uint8_t unused_1;
    std::uint8_t fragment_count;
    std::uint8_t unused_2;
    ParameterWord fragment_speed_percent;
    std::uint8_t fragment_turn_degrees;
    std::uint8_t fragment_explosion_size;
};

static_assert(sizeof(BananaBombParameters) == 16);

// Shotgun.
struct ShotgunParameters {
    ParameterCommon common;
    std::uint8_t damage;
    std::uint8_t push_percent;
    std::uint8_t unknown_1;
    std::uint8_t burst;
    std::uint8_t wobble_degrees;
};

static_assert(sizeof(ShotgunParameters) == 9);

// Handgun.
struct HandgunParameters {
    ParameterCommon common;
    std::uint8_t damage;
    std::uint8_t push_percent;
    std::uint8_t unknown_1;
    std::uint8_t burst;
    std::uint8_t wobble_degrees;
};

static_assert(sizeof(HandgunParameters) == 9);

// Uzi.
struct UziParameters {
    ParameterCommon common;
    std::uint8_t damage;
    std::uint8_t push_percent;
    std::uint8_t unknown_1;
    std::uint8_t burst;
    std::uint8_t wobble_degrees;
};

static_assert(sizeof(UziParameters) == 9);

// Minigun.
struct MinigunParameters {
    ParameterCommon common;
    std::uint8_t damage;
    std::uint8_t push_percent;
    std::uint8_t unknown_1;
    std::uint8_t burst;
    std::uint8_t wobble_degrees;
};

static_assert(sizeof(MinigunParameters) == 9);

// Fire Punch.
struct FirePunchParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
    std::uint8_t rise;
};

static_assert(sizeof(FirePunchParameters) == 8);

// Dragon Ball.
struct DragonBallParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
    std::uint8_t unused_1;
    ParameterWord range_ms;
};

static_assert(sizeof(DragonBallParameters) == 10);

// Kamikaze.
struct KamikazeParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
    std::uint8_t unused_1;
    ParameterWord flight_ms;
    std::uint8_t blast_strength;
};

static_assert(sizeof(KamikazeParameters) == 11);

// Prod.
struct ProdParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
};

static_assert(sizeof(ProdParameters) == 7);

// Dynamite.
struct DynamiteParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
};

static_assert(sizeof(DynamiteParameters) == 8);

// Mine.
struct MineParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t unknown_2;
    std::uint8_t unknown_1;
    std::int8_t arm_seconds;
};

static_assert(sizeof(MineParameters) == 8);

// Sheep.
struct SheepParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
};

static_assert(sizeof(SheepParameters) == 8);

// Super Sheep, Aqua Sheep.
struct SuperSheepParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
};

static_assert(sizeof(SuperSheepParameters) == 8);

// Air Strike.
struct AirStrikeParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t drops;
};

static_assert(sizeof(AirStrikeParameters) == 8);

// Napalm Strike.
struct NapalmStrikeParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t drops;
    std::uint8_t flames;
    std::uint8_t flame_lifetime_twentieths;
    std::uint8_t flame_spread_divisor;
};

static_assert(sizeof(NapalmStrikeParameters) == 11);

// Blow Torch.
struct BlowTorchParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
    std::uint8_t unused_1;
    ParameterWord tool_ms;
};

static_assert(sizeof(BlowTorchParameters) == 10);

// Pneumatic Drill.
struct PneumaticDrillParameters {
    ParameterCommon common;
    std::uint8_t strength;
    std::uint8_t degrees;
    std::uint8_t damage;
    std::uint8_t unused_1;
    ParameterWord tool_ms;
};

static_assert(sizeof(PneumaticDrillParameters) == 10);

// Girder.
struct GirderParameters {
    ParameterCommon common;
};

static_assert(sizeof(GirderParameters) == 4);

// Baseball Bat.
struct BaseballBatParameters {
    ParameterCommon common;
    std::uint8_t parameter;
    std::uint8_t options;
};

static_assert(sizeof(BaseballBatParameters) == 6);

// Ninja Rope.
struct NinjaRopeParameters {
    ParameterCommon common;
    std::uint8_t unknown_1;
    std::uint8_t unknown_2;
    std::uint8_t swing_mode;
};

static_assert(sizeof(NinjaRopeParameters) == 7);

// Bungee.
struct BungeeParameters {
    ParameterCommon common;
};

static_assert(sizeof(BungeeParameters) == 4);

// Parachute.
struct ParachuteParameters {
    ParameterCommon common;
    std::uint8_t options;
};

static_assert(sizeof(ParachuteParameters) == 5);

// Teleport.
struct TeleportParameters {
    ParameterCommon common;
};

static_assert(sizeof(TeleportParameters) == 4);

// Holy Grenade.
struct HolyGrenadeParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
    std::uint8_t wind_percent;
};

static_assert(sizeof(HolyGrenadeParameters) == 9);

// Petrol Bomb.
struct PetrolBombParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t flames;
    std::uint8_t flame_lifetime_twentieths;
    std::uint8_t flame_spread_divisor;
};

static_assert(sizeof(PetrolBombParameters) == 10);

// Mad Cow.
struct MadCowParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
};

static_assert(sizeof(MadCowParameters) == 7);

// Old Woman.
struct OldWomanParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
};

static_assert(sizeof(OldWomanParameters) == 8);

// Fast Walk.
struct FastWalkParameters {
    ParameterCommon common;
};

static_assert(sizeof(FastWalkParameters) == 4);

// Laser Sight.
struct LaserSightParameters {
    ParameterCommon common;
};

static_assert(sizeof(LaserSightParameters) == 4);

// Damage X2.
struct DamageX2Parameters {
    ParameterCommon common;
};

static_assert(sizeof(DamageX2Parameters) == 4);

// Invisibility.
struct InvisibilityParameters {
    ParameterCommon common;
};

static_assert(sizeof(InvisibilityParameters) == 4);

// Low Gravity.
struct LowGravityParameters {
    ParameterCommon common;
};

static_assert(sizeof(LowGravityParameters) == 4);

// Crate Spy.
struct CrateSpyParameters {
    ParameterCommon common;
};

static_assert(sizeof(CrateSpyParameters) == 4);

// Jet Pack.
struct JetPackParameters {
    ParameterCommon common;
    std::uint8_t fuel;
};

static_assert(sizeof(JetPackParameters) == 5);

// Double Time.
struct DoubleTimeParameters {
    ParameterCommon common;
};

static_assert(sizeof(DoubleTimeParameters) == 4);

// Crate Shower.
struct CrateShowerParameters {
    ParameterCommon common;
};

static_assert(sizeof(CrateShowerParameters) == 4);

// Skunk.
struct SkunkParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
    std::uint8_t gas_strength;
};

static_assert(sizeof(SkunkParameters) == 9);

// Longbow.
struct LongbowParameters {
    ParameterCommon common;
    std::uint8_t shape;
};

static_assert(sizeof(LongbowParameters) == 5);

// Axe.
struct AxeParameters {
    ParameterCommon common;
    std::uint8_t unknown_1;
};

static_assert(sizeof(AxeParameters) == 5);

// Flame Thrower.
struct FlameThrowerParameters {
    ParameterCommon common;
    std::uint8_t burst;
};

static_assert(sizeof(FlameThrowerParameters) == 5);

// Sheep Launcher.
struct SheepLauncherParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
    std::uint8_t fuse_seconds;
};

static_assert(sizeof(SheepLauncherParameters) == 8);

// Mole Bomb.
struct MoleBombParameters {
    ParameterCommon common;
    std::uint8_t explosion_size;
    std::uint8_t explosion_push_percent;
    std::uint8_t explosion_drop_percent;
};

static_assert(sizeof(MoleBombParameters) == 7);

// Select Worm.
struct SelectWormParameters {
    ParameterCommon common;
};

static_assert(sizeof(SelectWormParameters) == 4);

struct WeaponParameters {
    BazookaParameters bazooka;
    HomingMissileParameters homing_missile;
    MortarParameters mortar;
    HomingPigeonParameters homing_pigeon;
    GrenadeParameters grenade;
    std::array<std::uint8_t, 1> unused_1;
    ClusterBombParameters cluster_bomb;
    BananaBombParameters banana_bomb;
    std::array<std::uint8_t, 18> unused_2;
    ShotgunParameters shotgun;
    HandgunParameters handgun;
    UziParameters uzi;
    MinigunParameters minigun;
    FirePunchParameters fire_punch;
    DragonBallParameters dragon_ball;
    KamikazeParameters kamikaze;
    std::array<std::uint8_t, 1> unused_3;
    ProdParameters prod;
    DynamiteParameters dynamite;
    MineParameters mine;
    SheepParameters sheep;
    SuperSheepParameters super_sheep;
    AirStrikeParameters air_strike;
    std::array<std::uint8_t, 13> unused_4;
    NapalmStrikeParameters napalm_strike;
    std::array<std::uint8_t, 1> unused_5;
    BlowTorchParameters blow_torch;
    PneumaticDrillParameters pneumatic_drill;
    GirderParameters girder;
    BaseballBatParameters baseball_bat;
    NinjaRopeParameters ninja_rope;
    BungeeParameters bungee;
    ParachuteParameters parachute;
    TeleportParameters teleport;
    HolyGrenadeParameters holy_grenade;
    PetrolBombParameters petrol_bomb;
    MadCowParameters mad_cow;
    OldWomanParameters old_woman;
    FastWalkParameters fast_walk;
    LaserSightParameters laser_sight;
    DamageX2Parameters damage_x2;
    InvisibilityParameters invisibility;
    LowGravityParameters low_gravity;
    CrateSpyParameters crate_spy;
    JetPackParameters jet_pack;
    DoubleTimeParameters double_time;
    CrateShowerParameters crate_shower;
    SkunkParameters skunk;
    LongbowParameters longbow;
    AxeParameters axe;
    FlameThrowerParameters flame_thrower;
    SheepLauncherParameters sheep_launcher;
    MoleBombParameters mole_bomb;
    SelectWormParameters select_worm;
};

static_assert(sizeof(WeaponParameters) == 0x198);
static_assert(offsetof(WeaponParameters, bazooka) == 0x0);
static_assert(offsetof(WeaponParameters, homing_missile) == 0x8);
static_assert(offsetof(WeaponParameters, mortar) == 0x14);
static_assert(offsetof(WeaponParameters, homing_pigeon) == 0x22);
static_assert(offsetof(WeaponParameters, grenade) == 0x2E);
static_assert(offsetof(WeaponParameters, cluster_bomb) == 0x38);
static_assert(offsetof(WeaponParameters, banana_bomb) == 0x48);
static_assert(offsetof(WeaponParameters, shotgun) == 0x6A);
static_assert(offsetof(WeaponParameters, handgun) == 0x73);
static_assert(offsetof(WeaponParameters, uzi) == 0x7C);
static_assert(offsetof(WeaponParameters, minigun) == 0x85);
static_assert(offsetof(WeaponParameters, fire_punch) == 0x8E);
static_assert(offsetof(WeaponParameters, dragon_ball) == 0x96);
static_assert(offsetof(WeaponParameters, kamikaze) == 0xA0);
static_assert(offsetof(WeaponParameters, prod) == 0xAC);
static_assert(offsetof(WeaponParameters, dynamite) == 0xB3);
static_assert(offsetof(WeaponParameters, mine) == 0xBB);
static_assert(offsetof(WeaponParameters, sheep) == 0xC3);
static_assert(offsetof(WeaponParameters, super_sheep) == 0xCB);
static_assert(offsetof(WeaponParameters, air_strike) == 0xD3);
static_assert(offsetof(WeaponParameters, napalm_strike) == 0xE8);
static_assert(offsetof(WeaponParameters, blow_torch) == 0xF4);
static_assert(offsetof(WeaponParameters, pneumatic_drill) == 0xFE);
static_assert(offsetof(WeaponParameters, girder) == 0x108);
static_assert(offsetof(WeaponParameters, baseball_bat) == 0x10C);
static_assert(offsetof(WeaponParameters, ninja_rope) == 0x112);
static_assert(offsetof(WeaponParameters, bungee) == 0x119);
static_assert(offsetof(WeaponParameters, parachute) == 0x11D);
static_assert(offsetof(WeaponParameters, teleport) == 0x122);
static_assert(offsetof(WeaponParameters, holy_grenade) == 0x126);
static_assert(offsetof(WeaponParameters, petrol_bomb) == 0x12F);
static_assert(offsetof(WeaponParameters, mad_cow) == 0x139);
static_assert(offsetof(WeaponParameters, old_woman) == 0x140);
static_assert(offsetof(WeaponParameters, fast_walk) == 0x148);
static_assert(offsetof(WeaponParameters, laser_sight) == 0x14C);
static_assert(offsetof(WeaponParameters, damage_x2) == 0x150);
static_assert(offsetof(WeaponParameters, invisibility) == 0x154);
static_assert(offsetof(WeaponParameters, low_gravity) == 0x158);
static_assert(offsetof(WeaponParameters, crate_spy) == 0x15C);
static_assert(offsetof(WeaponParameters, jet_pack) == 0x160);
static_assert(offsetof(WeaponParameters, double_time) == 0x165);
static_assert(offsetof(WeaponParameters, crate_shower) == 0x169);
static_assert(offsetof(WeaponParameters, skunk) == 0x16D);
static_assert(offsetof(WeaponParameters, longbow) == 0x176);
static_assert(offsetof(WeaponParameters, axe) == 0x17B);
static_assert(offsetof(WeaponParameters, flame_thrower) == 0x180);
static_assert(offsetof(WeaponParameters, sheep_launcher) == 0x185);
static_assert(offsetof(WeaponParameters, mole_bomb) == 0x18D);
static_assert(offsetof(WeaponParameters, select_worm) == 0x194);

}  // namespace wh::sim
