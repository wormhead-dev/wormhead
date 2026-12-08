// SPDX-License-Identifier: GPL-3.0-or-later
// A walking shot's frame (it and the functions under it), its take-off and
// its landing.
#include <weapons/walking_shot.hh>

#include <match/draws.hh>
#include <match/registry.hh>
#include <match/send.hh>
#include <objects/gas_cloud.hh>
#include <teams/team_records.hh>
#include <weapons/projectile.hh>
#include <weapons/projectile_sound.hh>
#include <world/collision.hh>
#include <world/entities.hh>
#include <world/entity_sound.hh>
#include <world/physics.hh>
#include <worms/worm_pickup.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/frame_rate.hh>
#include <wh/sim/messages/hold_camera.hh>
#include <wh/sim/messages/team_message.hh>

#include <cstdint>
#include <limits>
#include <utility>

namespace wh::sim {

namespace {

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_neg;
using math::wrapping_sub;

// The water's world list, as a collision layer bit.
constexpr std::uint32_t WATER_LAYER = layer_bit(Layer::WATER);
// A launch from a jumping worm hops at once.
constexpr std::int32_t LAUNCH_HOP_DEGREES = 40;
constexpr std::int32_t LAUNCH_HOP_POWER = 25;
// A jump's sound plays at most every 25 frames.
constexpr std::int32_t JUMP_SOUND_FRAMES = 25;
// A flying shot's loop under the water.
constexpr std::int32_t UNDER_WATER_LOOP = 0x10000 | std::to_underlying(ids::EffectSample::UNDER_WATER_LOOP);
constexpr std::int32_t TAKE_OFF_PRIORITY = 5;
// A flying shot moves 8 pixels a frame through the air, 4 under the water.
constexpr std::int32_t AIR_SPEED = 8;
constexpr std::int32_t WATER_SPEED = 4;

std::int32_t to_fixed(std::int32_t whole) { return Fixed::from_int(whole).raw(); }

Fixed above(Fixed y, std::int32_t whole) { return y - Fixed::from_int(whole); }

// a + b, held at the ends of the range from logic version 60 (as does from
// 196).
std::int32_t clamped_add(std::int32_t a, std::int32_t b) {
    const std::int32_t sum = wrapping_add(a, b);
    if (a < 0 && b < 0 && sum > 0) {
        return std::numeric_limits<std::int32_t>::min();
    }

    if (a > 0 && b > 0 && sum < 0) {
        return std::numeric_limits<std::int32_t>::max();
    }

    return sum;
}

// The 16.16 product's whole part shifted back, bits 16..47 of the 64-bit product.
std::int32_t scaled(std::int32_t value, Fixed by) {
    return static_cast<std::int32_t>((std::int64_t{value} * by.raw()) >> 16);
}

// A hop at `degrees` from straight up, toward the way it walks, as strong as
// `power` percent of 2.5 to 3.5 by a match draw.
void jump(Projectile& projectile, MatchDelivery& delivery, std::int32_t degrees, std::int32_t power) {
    MatchState& match = delivery.context();
    const auto roll = static_cast<std::int32_t>(draw_match_random(match) & 0xFFFF);
    const std::int32_t product = wrapping_mul(wrapping_add(roll, 0x28000), power);
    const std::int32_t strength = wrapping_add(product, product) / 100;
    const math::Angle angle{static_cast<std::uint16_t>(to_fixed(degrees) / 360)};
    const std::int32_t dx = wrapping_mul(scaled(strength, math::sine(angle)), projectile.block.direction);
    const std::int32_t dy = wrapping_neg(scaled(strength, math::cosine(angle)));
    impulse(delivery, delivery.self(), dx, dy, 0);
}

// The jump's sound, as the shot's own, at most every 25 frames: the stream
// keeps the frame it last played on.
void jump_sound(Projectile& projectile, MatchDelivery& delivery, std::int32_t sound) {
    ProjectileBlock& block = projectile.block;
    const auto frame = static_cast<std::int32_t>(delivery.context().data.frame.frame);
    if (sound == 0 || wrapping_sub(frame, block.jump_sound_frame) <= JUMP_SOUND_FRAMES) {
        return;
    }

    restart_own_table_sound(delivery, projectile.entity.block, sound, UNIT_SOUND);
    block.jump_sound_frame = frame;
}

// Whether the worm that fired it is jumping (its record's state).
bool fired_in_a_jump(MatchState& match, const LaunchParams& launch) {
    const auto team = static_cast<std::uint32_t>(launch.team);
    const auto worm = static_cast<std::uint32_t>(launch.worm);
    if (worm < 1 || worm > 8) {
        match.unported.note("a walking shot of no worm of its team, asked whether it was fired in a jump");
        return false;
    }

    return worm_record(match, team, worm).control_state == WormState::JUMPING;
}

// A step along the ground at its walking speed. Where the ground ends it
// jumps or explodes as its shot says; where it is stuck it turns round
// and, with a jump of its own, tries to hop up a step.
void walk(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ObjectId self = delivery.self();
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    const ShotConfig& shot = block.shot;
    if (block.just_launched != 0 && block.launch.team != 0 && fired_in_a_jump(match, block.launch)) {
        jump(projectile, delivery, LAUNCH_HOP_DEGREES, LAUNCH_HOP_POWER);
        return;
    }

    if (entity.halve_impulse != 0 || entity.drowned != 0 || physically_active(entity)) {
        return;
    }

    Fixed x = entity.x;
    Fixed y = entity.y;
    const Fixed start_y = y;
    const std::int32_t speed =
        static_cast<std::int32_t>(static_cast<std::uint32_t>(walk_speed_percent(shot)) << 17) / 100;
    const Slide slide =
        slide_x(match, self, Fixed::from_raw(wrapping_mul(speed, block.direction)), x, y, climb_pixels(shot));
    if (slide != Slide::BLOCKED) {
        static_cast<void>(move_to(match, self, x, y));
    }

    const std::int32_t stuck_degrees = stuck_jump_degrees(shot);
    bool stuck = false;

    if (slide == Slide::FALLING) {
        if (drop_jump_degrees(shot) < 0) {
            set_shot_state(entity, ProjectileState::EXPLODING);
            return;
        }

        if (drop_jump_degrees(shot) > 0 && stuck_degrees != 1) {
            jump(projectile, delivery, drop_jump_degrees(shot), drop_jump_power(shot));
            jump_sound(projectile, delivery, drop_jump_sound(shot));
            return;
        }

        stuck = stuck_degrees >= 0;
    } else if (slide == Slide::BLOCKED) {
        if (stuck_degrees >= 0) {
            block.direction = wrapping_neg(block.direction);
        }

        stuck = true;
    }

    const std::int32_t water = match.data.frame.water_level;
    if (y.whole() >= water) {
        y = Fixed::from_raw(wrapping_sub(to_fixed(water), Fixed::ONE_RAW));
        stuck = true;
    }

    if (stuck_degrees > 0) {
        if (math::wrapping_abs(wrapping_sub(y.raw(), start_y.raw())) >= 0x40000) {
            stuck = true;
        }

        // It looks for a way on: 60 pixels ahead and 8 up, then 30 ahead.
        const auto ahead = [&](std::int32_t whole) {
            return Fixed::from_raw(wrapping_add(wrapping_mul(block.direction, to_fixed(whole)), x.raw()));
        };

        if (!move_to(match, self, ahead(60), above(y, 8)) || !move_to(match, self, ahead(30), y)) {
            stuck = true;
        }

        if (stuck && !move_to(match, self, x, above(y, 48))) {
            stuck = false;
        }
    }

    // Back where it walked to, against the landscape alone.
    const std::uint32_t layers = entity.collides_with;
    entity.collides_with = layer_bit(Layer::LANDSCAPE);
    static_cast<void>(move_to(match, self, x, y));
    entity.collides_with = layers;

    if (!stuck || stuck_degrees == 0) {
        return;
    }

    if (stuck_degrees < 0) {
        set_shot_state(entity, ProjectileState::EXPLODING);
        return;
    }

    jump(projectile, delivery, stuck_degrees, stuck_jump_power(shot));
    jump_sound(projectile, delivery, stuck_jump_sound(shot));
}

// A flying shot moves along its heading, faster through the air, and
// explodes where it cannot. Reaching water it lands if it collides with the
// water, and otherwise dives, its loop in the air changed for the one under
// the water and back as it comes out. Above the water it throws a flame
// where it moves to (four secondary draws); the manager's camera holds a
// frame (message CAMERA); the scroll speed under the water is drawing.
void fly(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    const std::int32_t water = match.data.frame.water_level;
    const std::int32_t speed = entity.y.whole() < water ? AIR_SPEED : WATER_SPEED;
    const math::Angle heading{static_cast<std::uint16_t>(block.heading)};
    const std::int32_t speed_x = wrapping_mul(math::sine(heading).raw(), speed);
    const std::int32_t speed_y = wrapping_neg(wrapping_mul(math::cosine(heading).raw(), speed));
    entity.speed_x = Fixed::from_raw(speed_x);
    entity.speed_y = Fixed::from_raw(speed_y);
    const bool held = match.settings.rules().flying_shot_move_clamped();
    const Fixed x =
        Fixed::from_raw(held ? clamped_add(entity.x.raw(), speed_x) : wrapping_add(entity.x.raw(), speed_x));
    const Fixed y =
        Fixed::from_raw(held ? clamped_add(entity.y.raw(), speed_y) : wrapping_add(entity.y.raw(), speed_y));
    if (!move_to(match, delivery.self(), x, y)) {
        set_shot_state(entity, ProjectileState::EXPLODING);
    }

    const bool under_water = y.whole() >= water;
    const std::int32_t air_sound = block.shot.air_sound;
    if (!under_water) {
        if (block.skip_splash_camera != 0 && air_sound != 0) {
            start_flight_sound(delivery, entity, air_sound);
        }

        block.skip_splash_camera = 0;
    } else if ((entity.collides_with & WATER_LAYER) != 0) {
        land(projectile, delivery);
    } else if (block.skip_splash_camera == 0) {
        floating_changed(delivery, delivery.self());
        block.skip_splash_camera = 1;

        if (air_sound != 0) {
            start_flight_sound(delivery, entity, UNDER_WATER_LOOP);
        }
    }

    send_registered(delivery, 0, RegistryKind::MANAGER, HoldCamera{.frames = 1});
    if (!under_water) {
        delivery.emit(FlameSparked{.x = x, .y = y, .secondary_random = match.data.random.secondary_random});

        for (int draw = 0; draw < 4; ++draw) {
            draw_secondary_random(match);
        }

        return;
    }

    // The panel of team bars stays out.
    delivery.emit(PanelKeptOut{});
}

// The gas's delay counts down 20 ms a frame; once it has run out the shot
// gives off gas every frame until it drowns.
void release_gas(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    if (block.gas_released != 0 && block.drowned_handled == 0) {
        // A cloud 4 pixels behind it and below, under the launcher.
        const EntityBlock& entity = projectile.entity.block;
        const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
        if (owner == NO_OBJECT) {
            match.unported.note("a walking shot's gas without its launcher");
        } else {
            construct_gas_cloud(match, owner,
                                entity.x - Fixed::from_raw(static_cast<std::int32_t>(
                                               static_cast<std::uint32_t>(block.direction) << 18)),
                                entity.y + Fixed::from_int(4), block.shot.gas_strength, block.launch.team);
        }
    }

    if (block.shot.gas_delay_ms == 0) {
        return;
    }

    block.shot.gas_delay_ms = wrapping_sub(block.shot.gas_delay_ms, FRAME_MS);

    if (block.shot.gas_delay_ms <= 0) {
        block.shot.gas_delay_ms = 0;
        block.gas_released = 1;
    }
}

}  // namespace

void walk_frame(Projectile& projectile, MatchDelivery& delivery) {
    collect_crates_in_flight(projectile, delivery);

    if (projectile.block.phase == WalkPhase::FLYING) {
        fly(projectile, delivery);
    } else {
        walk(projectile, delivery);
    }

    release_gas(projectile, delivery);
}

void collect_crates_in_flight(Projectile& projectile, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    ProjectileBlock& block = projectile.block;
    const LaunchParams& launch = block.launch;
    if (launch.team == 0) {
        return;
    }

    if (launch.worm < 1 || launch.worm > 8) {
        match.unported.note("a walking shot of no worm of its team, taking crates in flight");
        return;
    }

    const Rules rules = match.settings.rules();
    CrateKind taken = CrateKind::NONE;

    do {
        bool double_time = false;
        taken = collect_crate(delivery, projectile.entity.block, static_cast<std::uint32_t>(launch.team),
                              static_cast<std::uint32_t>(launch.worm), &double_time);

        if (!rules.walking_shot_double_time() || !double_time) {
            continue;
        }

        const std::int32_t limit = match.settings.utility_turn_limit;
        if (limit != 0 && block.double_times_taken >= limit) {
            continue;
        }

        block.double_times_taken = wrapping_add(block.double_times_taken, 1);
        const auto share = math::divide(block.fuse_left_ms, block.double_times_taken);
        if (!share) {
            match.unported.note("a division WA.exe faults on (a Double Time's share of a fuse)");
            return;
        }

        block.fuse_left_ms = wrapping_add(block.fuse_left_ms, *share);
    } while (taken != CrateKind::NONE && rules.walking_shot_collects_every_crate());
}

void take_off(Projectile& projectile, MatchDelivery& delivery) {
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    block.phase = WalkPhase::FLYING;
    entity.settle_hold = 1;
    entity.speed_x = {};
    entity.speed_y = {};
    block.heading = 0;
    delivery.emit(ShotSpun{.shot = delivery.self(), .from_zero = true});

    if (block.launch.team != 0) {
        send_manager(delivery, FlightStarted{.team = block.launch.team});
    }

    if (block.shot.take_off_sound != 0) {
        queue_sound_at(delivery, entity, table_sound(block.shot.take_off_sound).sound, TAKE_OFF_PRIORITY);
    }

    if (block.shot.air_sound != 0) {
        start_flight_sound(delivery, entity, block.shot.air_sound);
    }

    entity.collides_with = block.shot.hits | flying_layers(block.shot);
}

void land(Projectile& projectile, MatchDelivery& delivery) {
    ProjectileBlock& block = projectile.block;
    EntityBlock& entity = projectile.entity.block;
    entity.speed_x = Fixed::from_raw(entity.speed_x.raw() / 3);
    entity.speed_y = Fixed::from_raw(entity.speed_y.raw() / 3);
    block.phase = WalkPhase::LANDED;
    entity.settle_hold = 0;
    block.direction = static_cast<std::uint16_t>(block.heading) < 0x8000 ? 1 : -1;

    if (block.launch.team != 0) {
        send_manager(delivery, FlightEnded{.team = block.launch.team});
        send_manager(delivery, ShotStopped{.team = block.launch.team});
    }

    if (block.shot.air_sound != 0) {
        stop_flight_sound(delivery);
    }

    entity.collides_with = block.shot.hits | block.shot.extra_layers;
}

}  // namespace wh::sim
