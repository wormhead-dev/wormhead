// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_fire_punch.hh>

#include <match/camera.hh>
#include <match/draws.hh>
#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <world/crater.hh>
#include <world/physics.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/events/effects_thrown.hh>

#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::size_t PUNCH_CUT = 3;
constexpr std::uint32_t FIRE_PUNCH_PUFF = 79;  // The game's sprite
constexpr std::int32_t RISING_GLYPH = 512;
constexpr std::int32_t FALLING_GLYPH = 283;
// The layers struck: worms standing and moving, swimming, and three kinds of
// object; from control rules 3 swinging worms, from 8 jumping ones.
constexpr std::uint32_t STRUCK_LAYERS = 0x20C4C;

// The shape is cut where the worm will be: a pixel row above it while it
// rises.
void cut_ahead(MatchDelivery& delivery, const EntityBlock& block) {
    if (block.speed_y.raw() >= 0) {
        return;
    }

    cut_landscape(delivery, PUNCH_CUT, block.x.whole(), (block.y + block.speed_y).whole());
}

// The weapon in hand: the punch's, for as long as the worm punches.
const WeaponDef* punch_of(const Worm& worm, MatchState& match) {
    const WeaponDef* const weapon = weapon_in_hand(worm, match);
    if (weapon == nullptr) {
        match.unported.note("a Fire Punch without the weapon in hand");
    }

    return weapon;
}

}  // namespace

void enter_fire_punch(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    reset_animation(worm.animation);
    queue_animation(worm.animation, RISING_GLYPH, match);
    EntityBlock& block = worm.entity.block;
    const WeaponDef* const weapon = punch_of(worm, match);
    if (weapon == nullptr) {
        return;
    }

    block.speed_x = {};
    block.speed_y =
        Fixed::from_raw(math::wrapping_mul(-0x60000, weapon_settings<FirePunchSettings>(*weapon).rise) / 100);
    cut_ahead(delivery, block);
}

void tick_fire_punch(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    record_worm_focus(match, worm);
    const EntityBlock& entity = worm.entity.block;
    const Fixed x = entity.x;
    const Fixed y = entity.y;
    const std::int32_t speed_y = entity.speed_y.raw();
    if (speed_y >= 0 && animation_frame(worm.animation).glyph != FALLING_GLYPH) {
        reset_animation(worm.animation);
        queue_animation(worm.animation, FALLING_GLYPH, match);
    }

    if (!physically_active(entity)) {
        set_state(worm, WormState::RECOIL, delivery);

        if (match.settings.rules().fire_punch_probes_ground()) {
            worm.block.probe_ground = 1;
        }
    } else if (speed_y < 0) {
        // The flame's spark takes four draws of the second generator.
        delivery.emit(SparkThrown{.x = x, .y = y, .secondary_random = match.data.random.secondary_random});

        for (int draw = 0; draw < 4; ++draw) {
            draw_secondary_random(match);
        }

        const WeaponDef* const held = punch_of(worm, match);
        if (held == nullptr) {
            return;
        }

        const WeaponDef& weapon = *held;
        const FirePunchSettings punch = weapon_settings<FirePunchSettings>(weapon);
        const math::Angle angle{static_cast<std::uint16_t>(math::wrapping_mul(punch.degrees, Fixed::ONE_RAW) / 360)};
        const std::int32_t strength = punch.strength;
        const std::int32_t facing = worm.block.facing;
        const std::uint8_t control = match.setup.control_rules;
        std::uint32_t layers = STRUCK_LAYERS;
        if (control >= 3) {
            layers |= 0x20;
        }

        if (control >= 8) {
            layers |= 0x10;
        }

        strike(delivery,
               Strike{.x = x + Fixed::from_raw(static_cast<std::int32_t>(static_cast<std::uint32_t>(facing) << 19)),
                      .y = y,
                      .reach_x = 0x100000,
                      .reach_y = 0x1E0000,
                      .damage = punch.damage,
                      .dx = math::wrapping_mul(math::wrapping_mul(math::sine(angle).raw(), strength) / 10, facing),
                      .dy = math::wrapping_mul(math::cosine(angle).raw(), strength) / -10,
                      .kind = PushKind::FIRE_PUNCH,
                      .layers = layers,
                      .at_rest_only = true,
                      .hit_sound = ids::EffectSample::FIRE_PUNCH_IMPACT,
                      .hit_puff = FIRE_PUNCH_PUFF});
    }

    cut_ahead(delivery, worm.entity.block);
}

}  // namespace wh::sim
