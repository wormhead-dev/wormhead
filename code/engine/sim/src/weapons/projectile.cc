// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/projectile.hh>

#include <effects/effects.hh>
#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/draws.hh>
#include <match/handles.hh>
#include <match/object_random.hh>
#include <match/send.hh>
#include <objects/fire.hh>
#include <teams/team_effects.hh>
#include <teams/team_records.hh>
#include <turn/attack_binding.hh>
#include <turn/immediate_shots.hh>
#include <weapons/homing_shot.hh>
#include <weapons/projectile_sound.hh>
#include <weapons/traits.hh>
#include <weapons/walking_shot.hh>
#include <weapons/weapon_load.hh>
#include <weapons/weapon_settings.hh>
#include <world/collision.hh>
#include <world/crater.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/explosions.hh>
#include <world/physics.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/team_header.hh>
#include <wh/sim/messages/team_message.hh>
#include <wh/sim/messages/turn_time_extended.hh>
#include <wh/sim/state/shot_looks.hh>

#include <algorithm>
#include <array>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// Its world list, and the registry keys of the object it is spawned
// under. The priorities of the sounds it queues.
constexpr std::int32_t SHOT_SOUND_PRIORITY = 5;
constexpr std::int32_t DELAY_SOUND_PRIORITY = 4;
// The sprite whose explosion smashes a vase.
constexpr std::int32_t VASE_SPRITE = std::to_underlying(ids::Sprite::VASE);
// The first shot's sprite of the Sheep Launcher's sheep (sheeplau.spr), the one
// shot that marks itself set off early.
constexpr std::int32_t SHEEP_LAUNCHER_SPRITE = std::to_underlying(ids::Sprite::SHEEPLAU);
// What the last 800 ms of a ticking fuse make a worm call out (the table); the fourth
// only from logic version 35, and from 44 only for grenade.spr's and hgrenade.spr's
// shots.
constexpr std::array FUSE_LINES{ids::SpeechCategory::RUN_AWAY, ids::SpeechCategory::TAKE_COVER,
                                ids::SpeechCategory::WHAT_THE, ids::SpeechCategory::GRENADE};
// What a projectile weighs in the match's weapon load, and the most the
// load may reach.
constexpr std::int32_t PROJECTILE_WEIGHT = 7;
// A burrowing shot cuts landscape cut 1 where it starts and takes shape 4;
// one of a second cycle jumps 2 pixels a frame its way and 8 up, from 8 higher.
constexpr std::size_t BURROW_CUT = 1;
constexpr std::uint32_t BURROW_SHAPE = 4;
constexpr std::int32_t BURROW_JUMP_SHIFT = 17;
constexpr std::int32_t BURROW_JUMP_PIXELS = 8;
constexpr std::int32_t BURROW_JUMP_SPEED = 0x80000;
// Underground: +0.1 along its path a frame, chips every third frame six
// tries across 0.15 of a turn 20 pixels out, the hole cut 1, and the ground
// 6 pixels below counted too; it comes out at most 100 pixels a frame up and
// 2 down.
constexpr std::int32_t DIG_STEP = 6553;
constexpr std::int32_t DIG_PATIENCE = 10;
constexpr std::int32_t DIG_CHIP_SPREAD = 0x2666;
constexpr std::int32_t DIG_CHIP_REACH = 20;
constexpr std::size_t DIG_CUT = 1;
constexpr std::int32_t DIG_FLOOR = 6;
constexpr std::int32_t SURFACE_RISE = 0x640000;
constexpr std::int32_t SURFACE_FALL = 0x20000;
// The water's world list, as a collision layer bit.
constexpr std::uint32_t WATER_LAYER = layer_bit(Layer::WATER);
// A shot's extra layer bit 30 makes it throw sparks.
constexpr std::uint32_t SPARKLES_BIT = 0x40000000;
constexpr std::int32_t STEER_STEP = 0x5B0;

// What it tells the manager (payload [team]).

// percent * 1.0 / 100.
Fixed percent(std::int32_t value) { return Fixed::from_raw(Fixed::from_int(value).raw() / 100); }

ShotSet shot_set_of(const WeaponDef& weapon) { return weapon_settings<LaunchSettings>(weapon).shots; }

ShotSet shot_set_of(const ProjectileBlock& block) {
    return {.shape = block.shape,
            .fixed_power_percent = block.fixed_power_percent,
            .fuse_ticks = block.fuse_ticks,
            .first_shot = block.first_shot,
            .fragments = block.fragments,
            .second_shot = block.second_shot};
}

void spawn_projectile(MatchDelivery& delivery, ObjectId owner, const ShotSet& shots, const LaunchParams& launch,
                      bool explode_next_frame);

// An explosion's size, varied by up to `variance` percent of it each way
// by the low byte of a match draw, which is made even without variance.
std::int32_t drawn_size(MatchState& match, std::int32_t size, std::int32_t variance) {
    const std::int32_t spread = wrapping_mul(size, variance) / 100;
    const auto roll = static_cast<std::uint8_t>(draw_match_random(match));
    const std::uint32_t offset = static_cast<std::uint32_t>(wrapping_mul(roll, spread)) / 0xFF;
    return wrapping_add(wrapping_sub(static_cast<std::int32_t>(offset), spread), size);
}

// The shot scatters fragments[2] of its weapon's second shots from where it
// exploded, in the direction fragments[5] gives in degrees (or, when
// negative, away from what it hit, by its speed then), each turned by up to
// fragments[6] degrees and as fast as fragments[3] percent of a full launch,
// less up to fragments[4] percent of that, two match draws a fragment. Each
// one's launch goes through the shot's own, numbered along the cycle; a
// walking or burrowing second shot leaves from where the shot was, at its
// speed. Fragments of a shot that waited to explode explode at their first
// frame. The shot's queued camera message is drawing. A cluster shot set off
// early then owes its team a Detonate.
void scatter_fragments(Projectile& projectile, Fixed x, Fixed y, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    const EntityBlock& entity = projectile.entity.block;
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a shot's fragments without their launcher");
        return;
    }

    std::int32_t degrees = block.fragments[5];
    if (degrees < 0) {
        const std::int32_t across = block.hit_speed_x.raw();
        const std::int32_t down = block.hit_speed_y.raw();
        if (wrapping_abs(down) <= wrapping_abs(across)) {
            degrees = across >= 0 ? 270 : 90;
        } else {
            degrees = down >= 0 ? 0 : 180;
        }
    }

    const bool waited = shot_state(entity) == ProjectileState::WAITED;
    const ShotSet shots = shot_set_of(block);

    for (std::int32_t made = 0; made < block.fragments[2];) {
        if (overloads(match, PROJECTILE_WEIGHT)) {
            // Too much in flight; by the rules the match shows a message
            // too (its text is drawing).
            if (!match.settings.rules().overload_shows_no_message()) {
                match.data.random.game_state = GameState::FAULT;
            }

            break;
        }

        const std::int32_t speed = percent(block.fragments[3]).raw();
        const std::int32_t spread = wrapping_mul(speed, block.fragments[4]) / 100;
        block.launch.cycle = ++made;
        const auto first = static_cast<std::uint16_t>(draw_match_random(match));
        const auto slowed = static_cast<std::int32_t>((std::int64_t{first} * spread) >> 16);
        const std::int32_t drawn = wrapping_add(wrapping_sub(slowed, spread), speed);
        const auto second = static_cast<std::uint16_t>(draw_match_random(match));
        const std::int32_t turn = wrapping_mul(block.fragments[6], std::int32_t{second} - 0x8000) / 360;
        const std::int32_t units = Fixed::from_int(degrees).raw() / 360;
        const math::Angle direction{static_cast<std::uint16_t>(wrapping_add(units, turn))};

        if (block.second_shot.flight == Flight::WALKING || block.second_shot.flight == Flight::BURROWING) {
            block.launch.speed_x =
                entity.speed_x.raw() != 0 ? entity.speed_x : Fixed::from_raw(block.direction >= 0 ? 0 : -1);
            block.launch.speed_y = entity.speed_y;
            block.launch.x = x;
            block.launch.y = y;
        } else {
            const std::int32_t sine = math::sine(direction).raw();
            const std::int32_t cosine = math::cosine(direction).raw();
            const auto along = [drawn](std::int32_t part) {
                return static_cast<std::int32_t>((std::int64_t{drawn} * part) >> 16);
            };
            block.launch.speed_x = Fixed::from_raw(wrapping_mul(24, along(sine)));
            block.launch.speed_y = Fixed::from_raw(wrapping_mul(-24, along(cosine)));
            block.launch.x = x + Fixed::from_raw(wrapping_mul(8, sine));
            block.launch.y = y - Fixed::from_raw(wrapping_mul(20, cosine));
        }

        spawn_projectile(delivery, owner, shots, block.launch, waited);
    }

    // A launched sheep set off early owes its team a Detonate.
    if (projectile.detonated_early != 0) {
        projectile.detonated_early = 0;

        if (block.launch.team != 0) {
            send_registered(delivery, 0, RegistryKind::MANAGER, DetonateOwed{.team = block.launch.team});
        }
    }
}

// The shot's explosion at (x, y), lowered by
// its drop; some shots then scatter fragments. Sprite 74's first smashes a
// vase, heard from the shot.
void explode_shot(Projectile& projectile, Fixed x, Fixed y, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ImmediateShotScope source(match, delivery.self());
    const ProjectileBlock& block = projectile.block;
    const ShotConfig& shot = block.shot;
    if (shot.sprite == VASE_SPRITE) {
        queue_sound_at(delivery, projectile.entity.block, ids::EffectSample::VASE_SMASH, SHOT_SOUND_PRIORITY);
    }

    if (const std::int32_t strength = drawn_size(match, shot.explosion_size, shot.explosion_size_variance);
        strength != 0) {
        const std::int32_t drop = wrapping_mul(shot.explosion_drop_percent, shot.explosion_size) / 200;
        const bool environmental = block.launch.team == 0;
        const AttackBinding binding(delivery.context(),
                                    environmental ? std::uint32_t{0} : static_cast<std::uint32_t>(block.launch.worm),
                                    environmental);
        explode(delivery, x, y + Fixed::from_int(drop), shot.explosion_push_percent, strength, 1, block.launch.team);
    }

    switch (fragments_of(block)) {
    case Fragments::SECOND_SHOTS:
    case Fragments::UNKNOWN_3:
        if (block.launch.cycle == 0) {
            scatter_fragments(projectile, x, y, delivery);
        }

        return;
    case Fragments::FIRE:
        throw_fire_fragments(match, x, y, block.fragments, block.launch.team);
        queue_sound_at_point(delivery, x, y, ids::EffectSample::PETROL, SHOT_SOUND_PRIORITY);
        return;
    default:
        return;
    }
}

// Its destructor: its weight leaves the load, the manager hears that its
// weapon is done with it, its handle goes back, its loops stop, and it
// leaves the match. Its display effects go (drawing).
void destroy_projectile(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ProjectileBlock& block = projectile.block;
    match.transient.weapon_load = wrapping_sub(match.transient.weapon_load, PROJECTILE_WEIGHT);

    if (block.launch.team != 0) {
        send_manager(delivery, ProjectileGone{.team = block.launch.team});
    }

    release_handle(match, block.handle_slot);
    stop_flight_sound(delivery);
    stop_digging_sound(delivery);

    if (block.team_told != 0) {
        send_manager(delivery, DetonatorGone{.team = block.launch.team});
    }

    if (block.phase == WalkPhase::FLYING) {
        land(projectile, delivery);
    }

    if (block.phase == WalkPhase::LANDED) {
        send_manager(delivery, StoppedShotGone{.team = block.launch.team});
    }

    destroy_entity(delivery, delivery.self());
}

}  // namespace

bool launch_explosion_holds_physics(const MatchState& match) { return match.setup.cluster_drop_keeps_countdown == 0; }

namespace {

// A * b * c >> 32, the first product signed and the second unsigned,
// as WA.exe's 64-bit helper takes them.
std::int32_t triple_product(std::int32_t a, std::int32_t b, std::int32_t c) {
    const auto ab = static_cast<std::uint64_t>(static_cast<std::int64_t>(a) * b);
    return static_cast<std::int32_t>(static_cast<std::uint32_t>((ab * static_cast<std::uint32_t>(c)) >> 32));
}

std::int32_t fixed_product(std::int32_t a, std::int32_t b) {
    return static_cast<std::int32_t>((static_cast<std::int64_t>(a) * b) >> 16);
}

// How far gravity has pulled it after `time`: g t^2, as the logic version
// computes it.
std::int32_t gravity_drop(std::int32_t time, std::int32_t gravity, bool exact) {
    return exact ? triple_product(time, time, gravity) : fixed_product(gravity, fixed_product(time, time));
}

// A burrowing shot underground follows its path: chips fly every third
// frame, it digs its hole along, and it comes out when it has gone ten
// frames without meeting the landscape or reached the water, leaving at most
// 2 pixels a frame up (100 down) along its path.
void dig(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    if (block.dig_frames == 0) {
        return;
    }

    const Rules rules = match.settings.rules();
    const std::int32_t gravity = felt_gravity(match);
    block.dig_time = wrapping_add(block.dig_time, DIG_STEP);
    const std::int32_t time = block.dig_time;
    const std::int32_t next = wrapping_add(time, DIG_STEP);
    const bool exact = rules.dig_drop_exact();
    const std::int32_t drop = gravity_drop(time, gravity, exact);
    const std::int32_t next_drop = gravity_drop(next, gravity, exact);
    const std::int32_t x = wrapping_add(fixed_product(block.dig_speed_x.raw(), time), block.dig_x.raw());
    const std::int32_t y =
        wrapping_add(wrapping_add(fixed_product(block.dig_speed_y.raw(), time), block.dig_y.raw()), drop / 2);
    const std::int32_t step_x =
        wrapping_add(fixed_product(block.dig_speed_x.raw(), next), wrapping_sub(block.dig_x.raw(), x));
    const std::int32_t step_y = wrapping_add(
        wrapping_sub(next_drop / 2, y), wrapping_add(fixed_product(block.dig_speed_y.raw(), next), block.dig_y.raw()));
    const std::int32_t heading =
        math::atan2(Fixed::from_raw(step_x), Fixed::from_raw(math::wrapping_neg(step_y))).units;

    if (static_cast<std::int32_t>(match.data.frame.frame) % 3 == 0) {
        throw_chips(delivery, Fixed::from_raw(x), Fixed::from_raw(y), heading, DIG_CHIP_SPREAD, DIG_CHIP_REACH);
    }

    const std::int32_t pixel_x = x >> 16;
    const std::int32_t pixel_y = y >> 16;
    if (cut_meets_landscape(match, DIG_CUT, pixel_x, pixel_y) ||
        cut_meets_landscape(match, DIG_CUT, pixel_x, wrapping_add(pixel_y, DIG_FLOOR))) {
        block.dig_frames = DIG_PATIENCE;
    } else {
        --block.dig_frames;
    }

    cut_landscape(delivery, DIG_CUT, pixel_x, pixel_y);
    entity.speed_x = Fixed::from_raw(step_x);
    entity.speed_y = Fixed::from_raw(step_y);

    if (!move_to(match, delivery.self(), Fixed::from_raw(x), Fixed::from_raw(y))) {
        set_shot_state(entity, ProjectileState::EXPLODING);
    }

    if (pixel_y < match.data.frame.water_level && block.dig_frames != 0) {
        return;
    }

    // It comes out, flying along its path.
    entity.settle_hold = 0;
    block.dig_frames = 0;
    block.surfaced = 1;
    const std::int32_t out_time = wrapping_add(time, Fixed::ONE_RAW);
    const std::int32_t out_drop = gravity_drop(out_time, gravity, rules.surfacing_drop_exact());
    const std::int32_t across =
        wrapping_add(fixed_product(block.dig_speed_x.raw(), out_time), wrapping_sub(block.dig_x.raw(), x));
    const std::int32_t down =
        wrapping_add(wrapping_add(fixed_product(block.dig_speed_y.raw(), out_time), wrapping_sub(out_drop / 2, y)),
                     block.dig_y.raw());
    const std::int32_t rise = std::clamp(down, -SURFACE_RISE, SURFACE_FALL);
    const auto scale = math::fixed_divide(rise, down);
    if (!scale) {
        // Coming out level, WA.exe divides 0 by 0; the shot leaves at
        // the speed it dug with (deviations.hh).
        match.deviations.note(Deviation::BURROW_SURFACES_LEVEL);
        return;
    }

    entity.speed_x = Fixed::from_raw(fixed_product(*scale, across));
    entity.speed_y = Fixed::from_raw(rise);
}

// A projectile's construction after the base constructor.
void construct(Projectile& projectile, const ShotSet& shots, const LaunchParams& launch, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    match.transient.weapon_load = wrapping_add(match.transient.weapon_load, PROJECTILE_WEIGHT);

    if (launch.team != 0) {
        send_manager(delivery, ProjectileLaunched{.team = launch.team});
    }

    block.handle_slot = take_handle(match);
    block.launch = launch;
    // The weapon's launch settings: its shape, its two shots and the fragments
    // between them.
    block.shape = shots.shape;
    block.fixed_power_percent = shots.fixed_power_percent;
    block.fuse_ticks = shots.fuse_ticks;
    block.first_shot = shots.first_shot;
    block.fragments = shots.fragments;
    block.second_shot = shots.second_shot;
    block.just_launched = 1;

    if (launch.cycle != 0) {
        // A later shot of a cycle takes the second shot, its sprite moved
        // along the cycle.
        block.shot = block.second_shot;
        const std::int32_t place = wrapping_sub(launch.cycle, 1);
        if (math::divide(place, block.shot.cycle_length)) {
            block.shot.sprite = wrapping_add(block.shot.sprite, place % block.shot.cycle_length);
        } else {
            match.unported.note("a division WA.exe faults on (a shot's place in its cycle)");
        }
    } else {
        // The first shot's launch sound, where it is launched.
        block.shot = block.first_shot;

        if (const std::int32_t sound = block.fragments[1]; sound != 0) {
            queue_sound_at_point(delivery, launch.x, launch.y, table_sound(sound).sound, SHOT_SOUND_PRIORITY);
        }
    }

    ShotConfig& shot = block.shot;
    if (shot.detonation != Detonation::NONE && launch.team != 0) {
        send_manager(delivery, DetonatorArmed{.team = launch.team});
        block.team_told = 1;
    }

    if (shot.fuse_ms == 0) {
        shot.fuse_ms = launch.fuse_ms;
    }

    if ((shot.flight == Flight::BALLISTIC || shot.flight == Flight::UNKNOWN_5) && shot.bounce_percent == 0) {
        shot.bounce_percent = launch.bounce;
    }

    block.direction = 1;

    if (!settings.rules().shot_counts_double_times()) {
        block.double_times_taken = 0x8000;
        block.unknown_2 = 8;
    }

    block.fuse_left_ms = shot.fuse_ms;
    block.delay_left = shot.delay_ms;
    // The sprite's spin, from where it starts: ((x + y) / 256 & 0xFFFF) / 20.
    const std::int32_t start = wrapping_add(launch.y.raw(), launch.x.raw()) / 256;
    block.spin_rate = static_cast<std::int32_t>(static_cast<std::uint16_t>(start)) / 20 + Fixed::ONE_RAW;

    // Its loop in flight (its display effects are drawing).
    if (shot.flight_sound != 0) {
        start_flight_sound(delivery, entity, shot.flight_sound);
    }

    entity.collides_with = shot.hits | layer_bit(Layer::LANDSCAPE);
    entity.mass = Fixed::from_raw(Fixed::ONE_RAW);
    entity.speed_y = launch.speed_y;
    entity.speed_x = launch.speed_x;
    entity.bounce_x = Fixed::from_raw(0x9999);

    switch (shot.flight) {
    case Flight::BALLISTIC:
    case Flight::UNKNOWN_5:
        entity.bounce_y = percent(shot.bounce_percent);

        if (settings.friction_from_percent) {
            entity.friction = percent(wrapping_mul(settings.friction_percent, shot.friction_percent) / 100);
        } else {
            entity.friction = Fixed::from_raw(wrapping_mul(settings.entity_friction, shot.friction_percent) / 100);
        }

        break;
    case Flight::WALKING:
        if (launch.speed_x.raw() < 0) {
            block.direction = -1;
        }

        entity.bounce_y = {};
        entity.friction = {};
        break;
    case Flight::BURROWING:
        // It neither bounces nor slows; a second cycle's shot jumps out of
        // the ground 2 pixels a frame its way and 8 up, from 8 pixels higher.
        // It cuts its hole where it starts and takes its burrowing shape if
        // that fits where the entity still is: not yet placed, 1024 pixels
        // above the map. Where the bigger shape does not fit the start, the
        // shot explodes there below.
        if (launch.speed_x.raw() < 0) {
            block.direction = -1;
        }

        entity.bounce_y = {};
        entity.bounce_x = {};
        entity.friction = {};

        if (launch.cycle != 0) {
            entity.speed_x = Fixed::from_raw(
                static_cast<std::int32_t>(static_cast<std::uint32_t>(block.direction) << BURROW_JUMP_SHIFT));
            block.launch.y -= Fixed::from_int(BURROW_JUMP_PIXELS);
            entity.speed_y = Fixed::from_raw(-BURROW_JUMP_SPEED);
        }

        cut_landscape(delivery, BURROW_CUT, static_cast<std::int16_t>(block.launch.x.whole()),
                      static_cast<std::int16_t>(block.launch.y.whole()));

        if (find_collision(match, delivery.self(), entity.x, entity.y, BURROW_SHAPE, entity.collides_with) ==
            NO_OBJECT) {
            entity.shape = BURROW_SHAPE;
        }

        break;
    default:
        break;
    }

    entity.speed_scale = percent(shot.speed_percent);
    entity.wind_scale = percent(shot.wind_percent);
    entity.gravity_scale = percent(shot.gravity_percent);
    entity.steps_past_walls = 0;
    entity.targetable = 1;

    if (!move_to(match, delivery.self(), block.launch.x, block.launch.y)) {
        // Something is in the way where it starts: it explodes there.
        explode_shot(projectile, block.launch.x, block.launch.y, delivery);

        if (launch_explosion_holds_physics(match)) {
            hold_physics(match, 12);
        }

        destroy_projectile(projectile, delivery);
        return;
    }

    switch (shot.flight) {
    case Flight::HOMING:
        entity.collides_with = shot.hits;
        break;
    case Flight::BALLISTIC:
    case Flight::WALKING:
    case Flight::UNKNOWN_5:
        entity.collides_with = shot.extra_layers | shot.hits;
        break;
    case Flight::BURROWING:
        entity.collides_with = shot.hits | WATER_LAYER | layer_bit(Layer::LANDSCAPE);
        break;
    default:
        break;
    }

    hold_physics(match, 12);

    if (!settings.projectiles_start_awake) {
        entity.resting = -1;
    }
}

// A sparkling shot throws a spark (four secondary draws) each time its
// sparkle passes 1.0; the sparkle's rate grows with its hits and fades by
// 3276 a frame.
void sparkle(ProjectileBlock& block, Fixed x, Fixed y, MatchDelivery& delivery) {
    MatchState& match = delivery.context();

    if ((block.shot.extra_layers & SPARKLES_BIT) == 0) {
        return;
    }

    block.sparkle_progress = wrapping_add(block.sparkle_progress, block.sparkle_rate);

    for (; (static_cast<std::uint32_t>(block.sparkle_progress) & 0xFFFF0000) != 0;
         block.sparkle_progress = wrapping_sub(block.sparkle_progress, Fixed::ONE_RAW)) {
        delivery.emit(SparkThrown{.x = x, .y = y, .secondary_random = match.data.random.secondary_random});

        for (int draw = 0; draw < 4; ++draw) {
            draw_secondary_random(match);
        }
    }

    block.sparkle_rate = std::clamp(wrapping_sub(block.sparkle_rate, 3276), 0, Fixed::ONE_RAW);
}

// Its sprite's turn each frame: by a hundredth, a fiftieth or a
// twenty-fifth of its spin rate for the look's spin modes 4, 5 and 6.
void spin_sprite(const ProjectileBlock& block, MatchDelivery& delivery) {
    constexpr std::int32_t FIRST_SPUN = 4;
    constexpr std::array<std::int32_t, 3> SHARES{100, 50, 25};
    const std::int32_t mode = block.homing_started != 0 ? homing_look(block.shot).spin : block.shot.spin_mode;
    const std::int32_t index = mode - FIRST_SPUN;
    if (index < 0 || index >= static_cast<std::int32_t>(SHARES.size())) {
        return;
    }

    delivery.emit(
        ShotSpun{.shot = delivery.self(), .turn = block.spin_rate / SHARES.at(static_cast<std::size_t>(index))});
}

// Its trail: above the water a puff of smoke (two secondary draws) each
// time the trail passes 1.0, in the water a bubble (one draw). A homing
// shot's trail rates change once it starts homing.
void trail(ProjectileBlock& block, const EntityBlock& entity, Fixed x, Fixed y, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ShotConfig& shot = block.shot;
    const bool homing = block.homing_started != 0;
    // The smoke's sprite and its ageing: the shot's, or once it homes its
    // second trail's.
    const SecondTrail second = second_trail(shot);
    const std::int32_t sprite = homing ? second.kind : shot.trail_kind;
    const std::int32_t scale = homing ? second.scale : shot.trail_scale;

    if (entity.drowned == 0 && entity.halve_impulse == 0 && y.whole() < match.data.frame.water_level) {
        const std::int32_t rate = homing ? second.rate : shot.trail_rate;
        block.trail_progress = wrapping_add(block.trail_progress, Fixed::from_int(rate).raw() / 25);

        for (; block.trail_progress >= Fixed::ONE_RAW;
             block.trail_progress = wrapping_sub(block.trail_progress, Fixed::ONE_RAW)) {
            delivery.emit(TrailLeft{.bubble = false,
                                    .x = x,
                                    .y = y,
                                    .sprite = sprite,
                                    .scale = scale,
                                    .water_line = match.data.frame.water_level,
                                    .secondary_random = match.data.random.secondary_random});
            draw_secondary_random(match);
            draw_secondary_random(match);
        }

        return;
    }

    const std::int32_t rate = homing ? second.bubble_rate : shot.bubble_rate;
    block.trail_progress = wrapping_add(block.trail_progress, Fixed::from_int(rate).raw() / 200);

    for (; block.trail_progress >= Fixed::ONE_RAW;
         block.trail_progress = wrapping_sub(block.trail_progress, Fixed::ONE_RAW)) {
        delivery.emit(TrailLeft{.bubble = true,
                                .x = x,
                                .y = y,
                                .sprite = sprite,
                                .scale = scale,
                                .water_line = match.data.frame.water_level,
                                .secondary_random = match.data.random.secondary_random});
        draw_secondary_random(match);
    }
}

// The line a match draw picks of the fuse lines, called out by the team of
// the worm nearest the shot within twice its first shot's explosion.
void call_out_fuse(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ProjectileBlock& block = projectile.block;
    const Rules rules = match.settings.rules();
    const auto all = static_cast<std::uint32_t>(FUSE_LINES.size());
    const bool all_lines =
        rules.fuse_calls_every_line() &&
        (!rules.last_fuse_line_for_two_sprites() || block.shot.sprite == std::to_underlying(ids::Sprite::GRENADE) ||
         block.shot.sprite == std::to_underlying(ids::Sprite::HGRENADE));
    const std::uint32_t lines = all_lines ? all : all - 1;
    const std::int32_t reach = wrapping_mul(2, block.first_shot.explosion_size);
    const std::uint32_t draw = draw_match_random(match);
    call_out_near_shot(delivery, projectile.entity.block, FUSE_LINES.at(((draw >> 16) & 0xFF) % lines), reach);
}

// Message FRAME: its frame.
void frame(Projectile& projectile, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const Settings& settings = match.settings;
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    ShotConfig& shot = block.shot;
    if (settings.rules().steer_at_next_frame()) {
        block.heading = wrapping_add(block.heading, block.steer);
        block.steer = 0;
    }

    receive_as_entity(projectile.entity, message, delivery);
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    sparkle(block, x, y, delivery);
    spin_sprite(block, delivery);

    if (physically_active(entity) && entity.drowned == 0 && entity.halve_impulse == 0) {
        // A random push each frame, scaled by its wobble.
        const auto wobble = [&] {
            const std::int32_t roll = static_cast<std::int32_t>((draw_match_random(match) >> 8) & 0xFFFF) - 0x8000;
            return wrapping_mul(shot.wobble_percent, roll) / 100;
        };
        const std::int32_t dx = wobble();
        const std::int32_t dy = wobble();
        impulse(delivery, delivery.self(), dx, dy, 0);
    }

    const Fixed fall = entity.speed_y;

    if (entity.drowned == 0) {
        if (block.fuse_left_ms != 0) {
            block.fuse_left_ms = wrapping_sub(block.fuse_left_ms, FRAME_MS);

            if (block.fuse_left_ms <= 0) {
                // Its loop in flight stops when the fuse runs out.
                block.fuse_left_ms = 0;
                stop_flight_sound(delivery);
            }

            if (block.fuse_left_ms < 800 && block.fuse_ticks != 0 && block.launch.cycle == 0) {
                call_out_fuse(projectile, delivery);
                block.fuse_ticks = 0;
            }
        } else if (block.delay_left != 0) {
            if (shot.delay_waits_for_rest == 0 || !physically_active(entity)) {
                block.delay_left = std::max(wrapping_sub(block.delay_left, 20), 0);

                if (block.delay_sound_queued == 0) {
                    queue_sound_at(delivery, entity, table_sound(shot.delay_sound).sound, DELAY_SOUND_PRIORITY);
                }

                block.delay_sound_queued = 1;
            }
        } else if (shot.flight == Flight::WALKING && takes_to_the_air(shot) && block.phase == WalkPhase::FLYING) {
            land(projectile, delivery);
        } else {
            set_shot_state(entity, ProjectileState::EXPLODING);
        }
    }

    // Too far past the map's sides it explodes.
    if (wrapping_abs(wrapping_sub(x.whole(), match.setup.map_width / 2)) >= match.setup.side_limit) {
        set_shot_state(entity, ProjectileState::EXPLODING);
    }

    // A flying or landed walking shot is looked at.
    if (block.phase != WalkPhase::WALKING) {
        set_focus(match, x, y);
    }

    if (entity.drowned != 0 && block.phase == WalkPhase::FLYING) {
        land(projectile, delivery);
    }

    if ((shot.flight == Flight::BALLISTIC || shot.flight == Flight::UNKNOWN_5) && !physically_active(entity) &&
        shot.bounces_left != 0 && (shot.bounce_directions & 8) != 0) {
        set_shot_state(entity, ProjectileState::EXPLODING);
    }

    // Below the map's bottom (a homing shot's, 128 pixels lower) it is gone.
    const std::int32_t bottom = wrapping_add(match.data.frame.lowest_spawn_y, block.homing_started != 0 ? 0x80 : 0);
    if (y.whole() >= bottom) {
        hold_physics(match, 12);
        destroy_projectile(projectile, delivery);
        return;
    }

    switch (shot.flight) {
    case Flight::HOMING:
        if (entity.drowned != 0 && (shot.hits & WATER_LAYER) != 0) {
            shot.flight = Flight::NONE;
        } else {
            home(projectile, delivery);
        }

        break;
    case Flight::WALKING:
        walk_frame(projectile, delivery);
        break;
    case Flight::BURROWING:
        dig(projectile, delivery);
        break;
    case Flight::UNKNOWN_5:
        collect_crates_in_flight(projectile, delivery);
        break;
    default:
        break;
    }

    // A detonated shot whose team has no worm in play any more loses its
    // detonator and goes off within three seconds.
    if (block.launch.team != 0 && shot.detonation != Detonation::NONE &&
        team_record(match, static_cast<std::uint32_t>(block.launch.team)).active_worm == 0) {
        block.fuse_left_ms = std::min(block.fuse_left_ms, 3000);
        shot.fuse_shown_ms = 0;
        shot.detonation = Detonation::NONE;
    }

    if (shot_state(entity) != ProjectileState::FLYING) {
        explode_shot(projectile, x, y, delivery);
        hold_physics(match, 12);
        destroy_projectile(projectile, delivery);
        return;
    }

    trail(block, entity, x, y, delivery);

    // A fall into the water faster than a pixel a frame splashes.
    if (entity.halve_impulse != 0) {
        if (block.in_water_announced == 0 && wrapping_abs(fall.raw()) > Fixed::ONE_RAW) {
            queue_sound_at(delivery, entity, ids::EffectSample::SPLASH, SHOT_SOUND_PRIORITY);
        }

        block.in_water_announced = 1;
    } else {
        block.in_water_announced = 0;
    }

    release_flight_sound(delivery);
    hold_digging_sound(delivery, entity, block.dig_frames != 0, digging_sound(shot));

    if (entity.drowned != 0 && block.drowned_handled == 0) {
        shot.detonation = Detonation::NONE;
        entity.collides_with = WATER_LAYER;
        stop_flight_sound(delivery);
        block.drowned_handled = 1;
    }

    hold_physics(match, 12);
    record_weapon_focus(match, x, y, entity.drowned != 0);
    block.just_launched = 0;
}

// Message EXPLOSION: an explosion pushes a shot the wind moves, or every shot
// by the scheme. By the rules, or by the scheme, the push is not only
// reported.
void hit_by_explosion(Projectile& projectile, const Message& message, MatchDelivery& delivery) {
    const Settings& settings = delivery.context().settings;
    const bool feels_wind = projectile.block.shot.wind_percent != 0;
    if (!settings.rules().explosion_pushes_shots() && !settings.explosions_push_projectiles) {
        if (feels_wind) {
            receive_as_entity(projectile.entity, message, delivery);
        }

        return;
    }

    if (!feels_wind && !settings.explosions_push_projectiles) {
        return;
    }

    // WA.exe copies the whole buffer and clears the reports word.
    Payload payload{};
    std::ranges::copy(message.payload.first(std::min(message.payload.size(), payload.size())), payload.begin());
    constexpr std::size_t REPORTS_WORD = offsetof(Explosion, reports) / sizeof(std::int32_t);
    payload[REPORTS_WORD] = 0;
    receive_as_entity(projectile.entity,
                      Message{.id = message.id, .sender = message.sender, .payload = payload, .size = message.size},
                      delivery);
}

// Message DETONATE: its team's fire key while it flies sets off its detonator.
void fire_key(Projectile& projectile, const Message& message, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    ShotConfig& shot = block.shot;
    if (decode<Detonate>(message).team != block.launch.team || entity.drowned != 0) {
        return;
    }

    if (shot.flight == Flight::WALKING && takes_to_the_air(shot)) {
        if (block.phase == WalkPhase::WALKING) {
            take_off(projectile, delivery);
            return;
        }

        if (block.phase == WalkPhase::FLYING && entity.y.whole() < match.data.frame.water_level) {
            land(projectile, delivery);
            return;
        }
    }

    switch (shot.detonation) {
    case Detonation::EXPLODES:
        // It explodes at its next frame.
        if (fragments_of(block) == Fragments::UNKNOWN_3) {
            set_shot_state(entity, ProjectileState::WAITED);
            return;
        }

        set_shot_state(entity, ProjectileState::EXPLODING);

        // A launched sheep may mark itself, by the rules.
        if (fragments_of(block) == Fragments::SECOND_SHOTS &&
            !match.settings.rules().launched_sheep_not_marked_early() &&
            block.first_shot.sprite == SHEEP_LAUNCHER_SPRITE) {
            projectile.detonated_early = 1;
        }

        return;
    case Detonation::CUTS_FUSE:
        // Its fuse is cut to under half a second.
        shot.fuse_shown_ms = 0;
        shot.detonation = Detonation::NONE;
        block.fuse_left_ms = static_cast<std::int32_t>((draw_match_random(match) & 0xFFFF) % 500);
        return;
    default:
        return;
    }
}

// A new projectile under `owner`: the spawner clears the object and the
// base constructor makes it an entity. One built to explode at its first
// frame is told so as a state change.
void spawn_projectile(MatchDelivery& delivery, ObjectId owner, const ShotSet& shots, const LaunchParams& launch,
                      bool explode_next_frame) {
    MatchState& match = delivery.context();
    Projectile projectile{};
    projectile.entity.block = new_entity_block(match, Layer::PROJECTILES, static_cast<std::uint32_t>(shots.shape));
    const ObjectId id = add_object(match, owner, std::move(projectile));
    keep_immediate_shot_object(match, id);
    join_world(match, id, Layer::PROJECTILES);
    delivery.call(id, [&](auto& object, MatchDelivery& own) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(object)>, Projectile>) {
            construct(object, shots, launch, own);

            if (explode_next_frame) {
                set_shot_state(object.entity.block, ProjectileState::EXPLODING);
            }
        }
    });
}

}  // namespace

void drop_projectile(MatchDelivery& delivery, ObjectId owner, const ShotSet& shots, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    if (overloads(match, PROJECTILE_WEIGHT)) {
        if (!match.settings.rules().overload_shows_no_message()) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }

    spawn_projectile(delivery, owner, shots, launch, false);
}

void launch_projectile(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    if (overloads(match, PROJECTILE_WEIGHT)) {
        // Too much in flight: by the rules the match also shows a
        // message (its text is drawing).
        if (!match.settings.rules().overload_shows_no_message()) {
            match.data.random.game_state = GameState::FAULT;
        }

        return;
    }

    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a projectile without its launcher");
        return;
    }

    spawn_projectile(delivery, owner, shot_set_of(weapon), launch, false);
}

void receive(Projectile& projectile, const Message& message, MatchDelivery& delivery) {
    ProjectileBlock& block = projectile.block;

    switch (message.id) {
    case MessageId::FRAME:
        frame(projectile, message, delivery);
        return;
    case MessageId::EXPLOSION:
        hit_by_explosion(projectile, message, delivery);
        return;
    case MessageId::DETONATE:
        fire_key(projectile, message, delivery);
        return;
    case MessageId::STEER_LEFT:
    case MessageId::STEER_RIGHT: {
        // Its team's turn keys steer a walking shot.
        if (decode<TeamHeader>(message).team != block.launch.team || block.phase != WalkPhase::FLYING) {
            return;
        }

        const std::int32_t turn = message.id == MessageId::STEER_LEFT ? -STEER_STEP : STEER_STEP;

        if (!delivery.context().settings.rules().steer_at_next_frame()) {
            block.heading = wrapping_add(block.heading, turn);
        } else {
            block.steer = std::clamp(wrapping_add(turn, block.steer), -STEER_STEP, STEER_STEP);
        }

        return;
    }
    case MessageId::TURN_TIME_EXTENDED: {
        // A walking shot's fuse grows by amount / doublings, or is made endless.
        const auto extended = decode<TurnTimeExtended>(message);
        if (extended.team != block.launch.team || block.shot.flight != Flight::WALKING) {
            return;
        }

        if (extended.amount < 0) {
            block.fuse_left_ms = 0x7FFFFFFF;
            return;
        }

        const auto added = math::divide(wrapping_mul(block.fuse_left_ms, extended.amount), extended.doublings);
        if (!added) {
            delivery.context().unported.note("a division WA.exe faults on (message TURN_TIME_EXTENDED)");
            return;
        }

        block.fuse_left_ms = wrapping_add(*added, block.fuse_left_ms);
        return;
    }
    default:
        // Drawing (3), the presentation's sprite frames (5) and the sounds
        // (122); nothing else reaches what it owns.
        return;
    }
}

bool projectile_confirm_hit(Projectile& projectile, ObjectId other, HitSide direction, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    ShotConfig& shot = block.shot;
    const Fixed speed_x = entity.speed_x;
    const Fixed speed_y = entity.speed_y;
    const std::int32_t fall = wrapping_abs(speed_y.raw());
    block.sparkle_rate = wrapping_add(block.sparkle_rate, wrapping_add(wrapping_abs(speed_x.raw()), fall) / 2);
    const EntityBase* const hit = entity_of(match, other);
    const std::uint32_t hit_layer = hit != nullptr ? 1u << (std::to_underlying(hit->block.layer) & 31) : 0;
    const auto explode_on_it = [&] {
        entity.targetable = 0;
        set_shot_state(entity, ProjectileState::EXPLODING);
        block.hit_speed_y = speed_y;
        block.hit_speed_x = speed_x;
        return true;
    };

    if (shot.flight == Flight::BURROWING) {
        if ((shot.hits & hit_layer) != 0 || block.surfaced != 0) {
            return explode_on_it();
        }

        if (block.dig_frames == 0) {
            // It goes into the landscape, on the path it flew.
            block.dig_x = entity.x;
            block.dig_y = entity.y;
            block.dig_speed_x = speed_x;
            block.dig_speed_y = speed_y;
            entity.settle_hold = 1;
            block.dig_time = 0;
            block.dig_frames = DIG_PATIENCE;
            return true;
        }
    }

    if ((shot.hits & hit_layer) != 0 || block.phase == WalkPhase::LANDED) {
        return explode_on_it();
    }

    if (shot.flight == Flight::WALKING &&
        !probe_position(match, delivery.self(), entity.x, entity.y + Fixed::from_int(1))) {
        entity.speed_x = {};
        entity.speed_y = {};
        return true;
    }

    const bool bounces = (shot.flight == Flight::BALLISTIC || shot.flight == Flight::UNKNOWN_5) &&
                         (shot.bounce_directions & (1u << std::to_underlying(direction))) != 0;
    if (bounces) {
        if (shot.bounces_left != 0) {
            shot.bounces_left = wrapping_sub(shot.bounces_left, 1);

            if (shot.bounces_left <= 0) {
                entity.targetable = 0;
                set_shot_state(entity, ProjectileState::EXPLODING);
                return true;
            }
        }

        if (static_cast<std::int32_t>(draw_match_random(match) & 0x3FF) % 100 < shot.reflect_percent) {
            // It turns back, carrying its fall into its run.
            const std::int32_t back = math::wrapping_neg(speed_x.raw());
            entity.speed_x = Fixed::from_raw(back >= 0 ? wrapping_add(back, fall) : wrapping_sub(back, fall));
            entity.speed_y = speed_y;
        }
    }

    const Fixed run = entity.speed_x;

    // A bouncing shot's bounce sound, as loud as a fifth of its speed.
    if ((shot.flight == Flight::BALLISTIC || shot.flight == Flight::UNKNOWN_5) && bounce_sound(shot) != 0) {
        const std::int32_t speed = wrapping_add(wrapping_abs(run.raw()), wrapping_abs(entity.speed_y.raw()));
        restart_own_table_sound(delivery, entity, bounce_sound(shot), speed / 5);
    }

    base_confirm_hit(delivery, projectile.entity, other, direction);

    if (bounces && shot.bounce_explosion_size != 0) {
        const ImmediateShotScope source(match, delivery.self());
        const Fixed x = entity.x;
        const Fixed y = entity.y;

        if (shot.sprite == std::to_underlying(ids::Sprite::SHEEPBRN)) {
            scatter_bounce_fires(match, x, y, block.launch.team);
        }

        const std::int32_t strength = drawn_size(match, shot.bounce_explosion_size, shot.bounce_explosion_variance);
        const bool environmental = block.launch.team == 0;
        const AttackBinding binding(delivery.context(),
                                    environmental ? std::uint32_t{0} : static_cast<std::uint32_t>(block.launch.worm),
                                    environmental);
        explode(delivery, x, y, shot.bounce_explosion_push, strength, 0, block.launch.team);
    }

    if ((shot.flight == Flight::WALKING) &&
        ((draw_match_random(match) & 0xF0000000) == 0 && (direction == HitSide::LEFT || direction == HitSide::RIGHT))) {
        // Now and then a walking shot turns to face its run.
        block.direction = run.raw() >= 0 ? 1 : -1;
    }

    return true;
}

void projectile_floating_changed(Projectile& projectile) {
    // The camera follows unless skipped: drawing.
    projectile.block.skip_splash_camera = 0;
}

}  // namespace wh::sim
