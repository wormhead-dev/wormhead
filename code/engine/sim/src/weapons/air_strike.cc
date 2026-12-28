// SPDX-License-Identifier: GPL-3.0-or-later
// A strike: it flies across, drops one a frame over its target, and is gone
// past the map's side.
#include <weapons/air_strike.hh>

#include <manager/turn.hh>
#include <match/camera.hh>
#include <match/object_random.hh>
#include <match/registry.hh>
#include <objects/mine.hh>
#include <objects/strike_worm.hh>
#include <teams/team_effects.hh>
#include <turn/immediate_shots.hh>
#include <weapons/projectile.hh>
#include <weapons/weapon_settings.hh>
#include <world/entity_sound.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::sim {

namespace {

constexpr std::int32_t CALL_IN_PRIORITY = 8;

using math::Fixed;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// Its height: 208 pixels above the map's top.
constexpr std::int32_t FLIGHT_HEIGHT = -0xD00000;
// It starts its run 1024 strike steps before the target.
constexpr std::int32_t RUN_UP_SHIFT = 10;
// A drop's speed across is in 25ths.
constexpr std::int32_t DROP_SPEED_DIVISOR = 25;
// Past the map's sides it is gone.
constexpr std::int32_t GONE_LEFT_OF = -0x4000000;
constexpr std::int32_t GONE_PAST_RIGHT = 1024;
constexpr std::int32_t AGE_STEP = 0x4000;
constexpr std::int32_t HELD_PHYSICS_FRAMES = 12;

// (count * spacing) pixels as 16.16, halved: half the row of drops.
std::int32_t half_row(const AirStrikeWeapon& weapon) {
    return Fixed::from_int(wrapping_mul(weapon.drops, weapon.spacing)).raw() / 2;
}

// Four thirds of the spacing, 16.16.
std::int32_t least_reach(const AirStrikeWeapon& weapon) {
    return Fixed::from_int(wrapping_mul(4, weapon.spacing) / 3).raw();
}

// One drop where the strike is, moving
// across at its drop speed, under the projectiles' launcher.
void drop_one(AirStrike& strike, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const ImmediateShotScope source(match, delivery.self());
    const AirStrikeBlock& block = strike.block;
    LaunchParams launch = block.launch;
    launch.x = block.x;
    launch.y = block.y;
    launch.speed_x =
        Fixed::from_raw(wrapping_mul(block.weapon.drop_speed, block.launch.speed_x.raw()) / DROP_SPEED_DIVISOR);
    launch.speed_y = {};
    launch.cycle = 0;
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a strike's drop without its launcher");
        return;
    }

    switch (block.weapon.drop) {
    case AirStrikeDrop::MINES:
        construct_mine(delivery, owner, drop_mines(block.weapon),
                       MineLaunch{.team = launch.team,
                                  .worm = launch.worm,
                                  .x = launch.x,
                                  .y = launch.y,
                                  .speed_x = launch.speed_x,
                                  .speed_y = launch.speed_y,
                                  .shot = {launch.target_x.raw(), launch.target_y.raw(), launch.cycle, launch.bounce,
                                           launch.fuse_ms}},
                       false, true);
        return;
    case AirStrikeDrop::STRIKE_WORMS:
        construct_strike_worm(match, owner, launch.team, launch.worm, launch.x, launch.y, launch.speed_x);
        return;
    case AirStrikeDrop::SHOTS:
        drop_projectile(delivery, owner, drop_shots(block.weapon), launch);
        return;
    default:
        return;
    }
}

// When it goes: it leaves the match.
void destroy_strike(MatchDelivery& delivery) { delivery.context().objects.remove(delivery.self()); }

// How far a drop drifts across while it falls from the strike's height to
// the target's, a frame at a time, as WA.exe counts it (wrapping at 32
// bits). Nothing when it never gets there: the loop's state repeats every
// 2 ** (33 - the trailing zero bits of the gravity) turns, so a drop that
// has not got there by then never does, and WA.exe loops for ever (no
// gravity, or the odd negative one).
std::optional<std::int32_t> fall_drift(std::int32_t gravity, std::int32_t target_y, std::int32_t drift_step) {
    const std::uint64_t period = std::uint64_t{1} << (33 - std::countr_zero(static_cast<std::uint32_t>(gravity)));
    std::int32_t fall = 0;
    std::int32_t drift = 0;
    std::int32_t height = FLIGHT_HEIGHT;
    for (std::uint64_t turn = 0; turn < period; ++turn) {
        fall = wrapping_add(fall, gravity);
        drift = wrapping_add(drift, drift_step);
        height = wrapping_add(height, fall);

        if (height >= target_y) {
            return drift;
        }
    }

    return std::nullopt;
}

// The cluster drop's construction after the registered object's base: its run
// starts 1024 steps before the target, and it drops within its reach of it,
// wider for drops that fall far.
void construct(AirStrike& strike, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    AirStrikeBlock& block = strike.block;
    const AirStrikeWeapon& weapon = block.weapon;
    block.x = block.launch.target_x - Fixed::from_raw(static_cast<std::int32_t>(
                                          static_cast<std::uint32_t>(block.launch.speed_x.raw()) << RUN_UP_SHIFT));
    block.y = Fixed::from_raw(FLIGHT_HEIGHT);
    block.drop_reach = half_row(weapon);

    // Shots that feel the wind drop within four thirds of their spacing.
    if (weapon.drop == AirStrikeDrop::SHOTS && drop_shots(weapon).first_shot.wind_percent != 0) {
        block.drop_reach = least_reach(weapon);
    } else {
        // How far a drop drifts across while it falls to the target's height.
        const std::int32_t target_y = block.launch.target_y.raw();
        std::int32_t drift = 0;
        if (target_y > FLIGHT_HEIGHT) {
            const std::optional<std::int32_t> drifted = fall_drift(
                felt_gravity(match), target_y, Fixed::from_int(weapon.drop_speed).raw() / DROP_SPEED_DIVISOR);
            if (!drifted) {
                // WA.exe hangs here; the strike is called off (deviations.hh).
                match.deviations.note(Deviation::STRIKE_NEVER_FALLS);
                destroy_strike(delivery);
                return;
            }

            drift = *drifted;
        }

        block.drop_reach = std::max(wrapping_add(block.drop_reach, drift), least_reach(weapon));
    }

    // Its sound as it is called in, priority 8: AIR_STRIKE heard from the
    // strike as it flies, any other on the screen.
    if (const std::int32_t sound = block.weapon.sound; sound != 0) {
        const auto sample = static_cast<ids::EffectSample>(sound & 0xFFFF);
        const SoundSource source =
            sample == ids::EffectSample::AIR_STRIKE
                ? SoundSource{.from = Heard::OBJECT, .x = block.x, .y = block.y, .object = delivery.self()}
                : SoundSource{};
        delivery.emit(SoundQueued{.sound = sample, .priority = CALL_IN_PRIORITY, .source = source});
    }

    hold_physics(match, HELD_PHYSICS_FRAMES);

    if (weapon.one_by_one != 0) {
        return;
    }

    for (std::int32_t index = 0; index < weapon.drops; ++index) {
        block.x =
            block.launch.target_x +
            Fixed::from_raw(wrapping_sub(Fixed::from_int(wrapping_mul(index, weapon.spacing)).raw(), half_row(weapon)));
        drop_one(strike, delivery);
    }

    destroy_strike(delivery);
}

// Message FRAME.
void frame(AirStrike& strike, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    AirStrikeBlock& block = strike.block;
    if (block.over_target == 0) {
        if (math::wrapping_abs(wrapping_sub(block.x.raw(), block.launch.target_x.raw())) <= block.drop_reach) {
            block.over_target = 1;
        }

        record_focus(match, block.x, block.y, FocusReason::STRIKE);
    }

    if (block.over_target != 0) {
        if (block.weapon.drops > 0) {
            drop_one(strike, delivery);
            --block.weapon.drops;
        } else {
            const std::int32_t way = block.launch.speed_x.raw();
            const bool gone =
                (way < 0 && block.x.raw() < GONE_LEFT_OF) ||
                (way > 0 &&
                 block.x.raw() >
                     static_cast<std::int32_t>(
                         static_cast<std::uint32_t>(wrapping_add(match.setup.map_width, GONE_PAST_RIGHT)) << 16));
            if (gone) {
                if (launch_explosion_holds_physics(match)) {
                    hold_physics(match, HELD_PHYSICS_FRAMES);
                }

                destroy_strike(delivery);
                return;
            }
        }
    }

    block.x += Fixed::from_raw(wrapping_mul(block.weapon.spacing, block.launch.speed_x.raw()));
    block.age = wrapping_add(block.age, AGE_STEP);
    hold_physics(match, HELD_PHYSICS_FRAMES);
}

}  // namespace

void launch_air_strike(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    MatchState& match = delivery.context();
    const ObjectId owner = find_registered(match.objects, 0, RegistryKind::LAUNCHER);
    if (owner == NO_OBJECT) {
        match.unported.note("a strike without its launcher");
        return;
    }

    AirStrike strike{};
    strike.block.weapon = strike_settings(weapon);
    strike.block.launch = launch;
    const ObjectId id = add_object(match, owner, strike);
    keep_immediate_shot_object(match, id);
    delivery.call(id, [&](auto& object, MatchDelivery& own) {
        if constexpr (std::same_as<std::remove_cvref_t<decltype(object)>, AirStrike>) {
            construct(object, own);
        }
    });
}

void receive(AirStrike& strike, const Message& message, MatchDelivery& delivery) {
    // Its sprite (message RENDER) is drawing; it takes no other message.
    if (message.id == MessageId::FRAME) {
        frame(strike, delivery);
    }
}

}  // namespace wh::sim
