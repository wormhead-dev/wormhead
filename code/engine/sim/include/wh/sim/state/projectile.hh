// SPDX-License-Identifier: GPL-3.0-or-later
// A projectile's stream state: the entity base and the 0x2D8 bytes after its
// tag 11 (the projectile's serializer). A weapon fires one under the object
// with registry keys (0, 25).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/sim/checksum/stream_block.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/kind_tag.hh>
#include <wh/sim/state/stream_keys.hh>

#include <array>
#include <cstddef>
#include <cstdint>

namespace wh::sim {

// What the firing worm hands the projectile (11 dwords).
struct LaunchParams {
    std::int32_t team = 0;     // the firing team, 0 for none
    std::int32_t worm = 0;
    math::Fixed x;
    math::Fixed y;
    math::Fixed speed_x;
    math::Fixed speed_y;
    math::Fixed target_x;      // the worm's cursor target
    math::Fixed target_y;
    // Nonzero picks the weapon's second shot, and how far along its
    // cycle the shot starts.
    std::int32_t cycle = 0;
    std::int32_t bounce = 0;   // the worm's bounce setting, 30 or 60 percent
    std::int32_t fuse_ms = 0;  // the worm's fuse setting

    friend bool operator==(const LaunchParams&, const LaunchParams&) = default;
};

static_assert(sizeof(LaunchParams) == 0x2C);
static_assert(StreamBlock<LaunchParams>);

// How a shot flies (ShotConfig::flight), named after the weapons of WA.exe's
// own table whose shots fly each way.
enum class Flight : std::int32_t {
    NONE = 0,         // the entity's physics alone; a homing shot that drowns becomes one
    HOMING = 1,       // turns toward its target: the Homing Missile, the Homing Pigeon, the Magic Bullet
    BALLISTIC = 2,    // flies, bounces and rolls: the Bazooka, the Mortar, the grenades and bombs, Dynamite
    WALKING = 3,      // walks along the ground: the sheep, the Mole Bomb, the Skunk, the walkers
    BURROWING = 4,    // digs through the landscape: the Mole Bomb's second shot
    UNKNOWN_5 = 5,  // bounces as a ballistic shot does; no weapon of WA.exe's table flies so
};

// What the fire key does to a shot in flight (ShotConfig::detonation,
// message DETONATE).
enum class Detonation : std::int32_t {
    NONE = 0,
    EXPLODES = 1,   // at its next frame: the sheep, the Super Banana, the Salvation Army, the Skunk
    CUTS_FUSE = 2,  // its fuse is cut to under half a second
};

// What a shot leaves when it explodes (the first of the seven words
// its explosion sends).
enum class Fragments : std::int32_t {
    NONE = 0,
    SECOND_SHOTS = 1,  // the weapon's second shots: the clusters, the bananas, the launched sheep, the moles
    FIRE = 2,  // the Petrol Bomb's
    UNKNOWN_3 = 3,  // of the second shots too
};

// One of a weapon's two shots (0xA8 bytes each, in its definition): how its
// projectile flies and what it does when it lands. A walking shot reads the
// bounce settings its own way (weapons/walking_shot.hh), and some flights keep
// their looks in them (wh/sim/state/shot_looks.hh).
struct ShotConfig {
    // The world lists it hits; an entity in one of them makes it
    // explode, and they are its collision layers.
    std::uint32_t hits;
    std::int32_t explosion_drop_percent;     // the explosion is this much of its size lower
    std::int32_t explosion_push_percent;
    std::int32_t explosion_size;
    std::int32_t explosion_size_variance;    // percent of the size, drawn
    std::int32_t cycle_length;
    std::int32_t sprite;                     // also its place in the cycle
    std::int32_t spin_mode;                  // how its sprite turns (drawing)
    std::int32_t trail_kind;                 // the smoke it leaves
    std::int32_t trail_rate;                 // puffs a frame, in 25ths
    std::int32_t trail_scale;
    std::int32_t bubble_rate;                // bubbles a frame under water, in 200ths
    std::int32_t speed_percent;              // of its speed kept every frame
    std::int32_t wind_percent;               // of the wind it feels
    std::int32_t wobble_percent;             // of a random push it gets every frame
    std::int32_t gravity_percent;
    std::int32_t fuse_shown_ms;
    std::int32_t fuse_ms;                    // 0 takes the worm's fuse setting
    std::int32_t flight_sound;  // its loop in flight
    // Once its fuse is out it explodes after a delay, which
    // counts down only while it rests if it waits for rest; the delay's first
    // frame queues a sound.
    std::int32_t delay_waits_for_rest;
    std::int32_t delay_sound;
    std::int32_t delay_ms;
    Detonation detonation;
    Flight flight;
    std::uint32_t extra_layers;              // more collision layers, for the ballistic and walking ones
    std::int32_t bounce_percent;             // 0 takes the worm's bounce setting
    std::int32_t friction_percent;
    // These four are read three ways: a bouncing shot's bounce settings (the
    // first its bounce's sound), a homing shot's second trail (kind, rate,
    // scale, bubble rate), which it leaves once it starts homing, and a
    // burrowing shot's digging sprites (wh/sim/state/shot_looks.hh).
    std::int32_t unknown_1;
    std::uint32_t bounce_directions;         // the sides, as bits, it bounces off
    std::int32_t reflect_percent;            // the chance a bounce reverses its run
    std::int32_t unknown_2;
    std::int32_t bounce_explosion_push;
    std::int32_t bounce_explosion_size;      // an explosion at every bounce, when set
    std::int32_t bounce_explosion_variance;
    std::int32_t bounces_left;               // it explodes at the last, when set
    // The rest, as a walking shot reads them:
    std::int32_t gas_delay_ms;               // once it runs out the shot gives off gas every frame
    std::int32_t gas_strength;  // the gas cloud's
    std::int32_t alternate_sprite;
    // Its two sprites in the air, taken in turn; a first one is what lets
    // the fire key take it into the air.
    std::int32_t air_sprite;
    std::int32_t second_air_sprite;
    std::int32_t take_off_sound;             // queued as it takes off
    std::int32_t air_sound;                  // its loop in the air
};

static_assert(sizeof(ShotConfig) == 0xA8);
static_assert(StreamBlock<ShotConfig>);

// A walking shot's part: a shot whose fire key takes it into the air (the
// Super Sheep) flies and is steered until it lands, and then walks on. Any
// shot explodes on what it hits once it has landed.
enum class WalkPhase : std::int32_t {
    WALKING = 0,
    FLYING = 1,  // its team's turn keys steer it
    LANDED = 2,
};

struct ProjectileBlock {
    std::int32_t unknown_1 = 0;
    std::int32_t homing_started = 0;       // its trail and sprite switch to the shot's second set
    std::int32_t homing_speed_x = 0;
    std::int32_t homing_speed_y = 0;
    std::int32_t in_water_announced = 0;   // its fall into the water has been heard
    std::int32_t drowned_handled = 0;
    std::int32_t trail_progress = 0;       // a puff or a bubble each time it passes 1.0
    // The Double Times a walking shot has picked up; 0x8000 below
    // logic version 210.
    std::int32_t double_times_taken = 0;
    std::int32_t unknown_2 = 0;        // 8 below logic version 210
    std::int32_t sparkle_progress = 0;
    std::int32_t sparkle_rate = 0;         // grows with its bounces, fades by a twentieth a frame
    std::int32_t spin_rate = 0;            // from where it was launched (drawing)
    std::int32_t handle_slot = 0;          // its slot in the entity-handle registry
    LaunchParams launch;
    std::int32_t shape = 0;                // its collision shape, from the weapon's definition
    std::int32_t fixed_power_percent = 0;  // a launch power that skips the charge
    // While set, the fuse's last 800 ms make the
    // nearest worm's team call out a line a match draw picks; it is cleared
    // then.
    std::int32_t fuse_ticks = 0;
    ShotConfig first_shot{};               // the weapon's first shot
    // From the weapon's definition; fragments_of reads the first, and the
    // second is the first shot's launch sound.
    std::array<std::int32_t, 7> fragments = {};
    ShotConfig second_shot{};              // the weapon's second shot
    ShotConfig shot{};                     // the shot it flies by
    std::int32_t fuse_left_ms = 0;
    std::int32_t delay_left = 0;
    std::int32_t delay_sound_queued = 0;
    std::int32_t just_launched = 0;        // cleared at the end of its first frame
    // Its next change of floating moves no camera; a flying
    // walking shot sets it while it is under the water.
    std::int32_t skip_splash_camera = 0;
    std::int32_t jump_sound_frame = 0;     // the frame a walking shot's jump last made its sound
    WalkPhase phase = WalkPhase::WALKING;
    std::int32_t heading = 0;              // a flying walking shot's, in sine-table units
    math::Fixed hit_speed_x;               // its speed when it hit what it explodes on
    math::Fixed hit_speed_y;
    std::int32_t gas_released = 0;  // its shot's gas delay ran out
    std::int32_t team_told = 0;           // its team heard message DETONATOR_ARMED
    // A burrowing shot underground: the frames it may go on without meeting
    // the landscape (10 while it digs), whether it has come out (its next
    // hit explodes it), and its path: the time along it, +0.1 a frame, from
    // where it went in at the speed it went in.
    std::int32_t dig_frames = 0;
    std::int32_t surfaced = 0;
    std::int32_t dig_time = 0;
    math::Fixed dig_x;
    math::Fixed dig_y;
    math::Fixed dig_speed_x;
    math::Fixed dig_speed_y;
    std::int32_t direction = 0;            // 1 or -1
    std::int32_t steer = 0;  // added to the heading at the next frame (messages STEER_LEFT, STEER_RIGHT)
    std::int32_t unknown_3 = 0;
};

static_assert(sizeof(ProjectileBlock) == 0x2D8);
static_assert(offsetof(ProjectileBlock, launch) == 0x34);
static_assert(offsetof(ProjectileBlock, shot) == 0x1D8);
static_assert(offsetof(ProjectileBlock, fuse_left_ms) == 0x280);
static_assert(offsetof(ProjectileBlock, direction) == 0x2CC);
static_assert(StreamBlock<ProjectileBlock>);

[[nodiscard]] constexpr Fragments fragments_of(const ProjectileBlock& block) {
    return static_cast<Fragments>(block.fragments[0]);
}

struct Projectile {
    static constexpr KindTag KIND_TAG = KindTag::PROJECTILE;
    StreamKeys keys;
    EntityBase entity;
    ProjectileBlock block;
    // Past the stream: a cluster shot set off by its team below logic
    // version 496; its fragments then owe the team a Detonate. The
    // constructors clear it.
    std::uint8_t detonated_early = 0;
};

}  // namespace wh::sim
