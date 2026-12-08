// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_axe.hh>

#include <weapons/melee.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_sound.hh>

#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

// The swing: raised (400, entered with the state), down (403) and back (406).
constexpr std::int32_t RAISE_GLYPH = 400;
constexpr std::int32_t SWING_GLYPH = 403;
constexpr std::int32_t RECOVER_GLYPH = 406;
constexpr std::int32_t WHOLE_ANIMATION = Fixed::ONE_RAW;
// The blade lands a quarter of the way through the swing.
constexpr std::int32_t BLADE_DOWN = 0x4000;
// The strike: 20 pixels ahead, reaching 28 sideways and 30 up or down,
// pushing 10 pixels down.
constexpr std::int32_t STRIKE_AHEAD = 0x140000;
constexpr std::int32_t STRIKE_REACH_X = 0x1C0000;
constexpr std::int32_t STRIKE_REACH_Y = 0x1E0000;
constexpr std::int32_t STRIKE_PUSH_DOWN = 0xA0000;
// The layers struck: worms standing and moving, swimming, and objects; from
// control rules 3 swinging worms, from 8 jumping ones.
constexpr std::uint32_t STRUCK_LAYERS = 0x21844;

void play(Worm& worm, std::int32_t glyph, MatchState& match) {
    reset_animation(worm.animation);
    queue_animation(worm.animation, glyph, match);
}

}  // namespace

void tick_axe(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    const AnimationFrame frame = animation_frame(worm.animation);
    switch (frame.glyph) {
    case RAISE_GLYPH:
        if (frame.value >= WHOLE_ANIMATION) {
            play(worm, SWING_GLYPH, match);
            // The swing's sound.
            restart_action(worm, delivery, ids::EffectSample::VIKING_AXE_RELEASE);
        }

        return;
    case SWING_GLYPH: {
        if (frame.value >= WHOLE_ANIMATION) {
            play(worm, RECOVER_GLYPH, match);
            return;
        }

        if (frame.value < BLADE_DOWN) {
            return;
        }

        const WormBlock& block = worm.block;
        const EntityBlock& entity = worm.entity.block;
        const WeaponDef& weapon = match.setup.weapons[block.weapon < WEAPON_COUNT ? block.weapon : 0];
        const std::uint8_t control = match.setup.control_rules;
        std::uint32_t layers = STRUCK_LAYERS;
        if (control >= 3) {
            layers |= 0x20;
        }

        if (control >= 8) {
            layers |= 0x10;
        }

        // The weapon's damage is the low byte of its options.
        strike(delivery, Strike{.x = entity.x + Fixed::from_raw(math::wrapping_mul(block.facing, STRIKE_AHEAD)),
                                .y = entity.y,
                                .reach_x = STRIKE_REACH_X,
                                .reach_y = STRIKE_REACH_Y,
                                .damage = static_cast<std::uint8_t>(weapon.options),
                                .dx = 0,
                                .dy = STRIKE_PUSH_DOWN,
                                .kind = PushKind::AXE,
                                .layers = layers,
                                .at_rest_only = true,
                                .hit_sound = ids::EffectSample::VIKING_AXE_IMPACT});
        return;
    }
    case RECOVER_GLYPH:
        if (frame.value >= WHOLE_ANIMATION) {
            set_state(worm, WormState::IDLE, delivery);
        }

        return;
    default:
        set_state(worm, WormState::IDLE, delivery);
        return;
    }
}

}  // namespace wh::sim
