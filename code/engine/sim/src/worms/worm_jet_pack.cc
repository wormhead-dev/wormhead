// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_jet_pack.hh>

#include <match/ease.hh>
#include <teams/team_effects.hh>
#include <world/entities.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>

#include <wh/ids/sprite_ids.hh>
#include <wh/ids/weapon.hh>
#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

namespace wh::sim {

namespace {

using math::wrapping_abs;
using math::wrapping_add;
using math::wrapping_mul;
using math::wrapping_sub;

// How far the body leans toward where the worm faces: 3.5.
constexpr std::int32_t LEAN = 0x38000;
// A key held lights its flame by 0.3 a frame, up to 1.0.
constexpr std::int32_t FLAME_STEP = 19660;
constexpr std::int32_t FULL_FLAME = math::Fixed::ONE_RAW;
// The body's sprites: 170 upright, one fewer per whole unit of lean past 0.5.
constexpr std::int32_t UPRIGHT_SPRITE = std::to_underlying(ids::Sprite::WJETFLY4);

std::int32_t fuel_setting(const MatchState& match) {
    const WeaponDef& jet_pack = match.setup.weapons[static_cast<std::size_t>(std::to_underlying(Weapon::JET_PACK))];
    return jet_pack.options & 0xFF;
}

std::int32_t lean_target(const WormBlock& block) { return block.facing >= 0 ? LEAN : -LEAN; }

std::int32_t lit(std::int32_t flame) { return std::clamp(wrapping_add(flame, FLAME_STEP), 0, FULL_FLAME); }

}  // namespace

void enter_jet_pack(Worm& worm, const MatchState& match) {
    WormBlock& block = worm.block;
    block.jet_pack_lean_target = lean_target(block);
    block.thrust_x = 0;
    block.thrust_y = 0;
    block.unknown_2 = 0;
    block.unknown_3 = 0;
    block.jet_pack_lean = block.jet_pack_lean_target;
    block.jet_pack_fuel = math::Fixed::from_int(fuel_setting(match)).raw();
}

void jet_pack_keys(Worm& worm, MatchDelivery& delivery) {
    const MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    const std::int32_t lift = wrapping_mul(5, felt_gravity(match)) / 3;
    std::int32_t push_x = 0;
    std::int32_t push_y = 0;
    if (block.left_held != block.right_held) {
        block.facing =
            wrapping_sub(static_cast<std::int32_t>(block.right_held), static_cast<std::int32_t>(block.left_held));
        push_x = block.left_held != 0 ? lift / -2 : lift / 2;
        block.thrust_x = lit(block.thrust_x);
    }

    if (block.up_held != 0) {
        block.thrust_y = lit(block.thrust_y);
        push_y = -lift;
    }

    impulse(delivery, delivery.self(), push_x, push_y, 0);

    if (const std::int32_t limit = match.settings.jet_pack_speed_limit; limit != 0) {
        EntityBlock& entity = worm.entity.block;
        const auto held = [limit](math::Fixed speed) {
            const std::int32_t raw = speed.raw();
            return math::Fixed::from_raw(raw < -limit ? -limit : raw > limit ? limit : raw);
        };
        entity.speed_x = held(entity.speed_x);
        entity.speed_y = held(entity.speed_y);
    }
}

void tick_jet_pack(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    block.jet_pack_lean_target = lean_target(block);
    ease_toward(math::Fixed::ONE_RAW, block.jet_pack_lean, block.jet_pack_lean_target);
    const std::int32_t leaning = wrapping_abs(block.jet_pack_lean);
    const std::int32_t tilt = leaning < 0x8000 ? 0 : wrapping_sub(leaning, 0x8000) >> 16;
    reset_animation(worm.animation);
    queue_animation(worm.animation, UPRIGHT_SPRITE - tilt, match);

    if (block.charge_suspended == 0) {
        const std::int32_t burned = wrapping_add(block.thrust_x, block.thrust_y) / 10;

        if (fuel_setting(match) == 0) {
            // An endless tank counts what it burns.
            block.jet_pack_fuel = wrapping_add(block.jet_pack_fuel, burned);
        } else if (block.jet_pack_fuel != 0) {
            block.jet_pack_fuel = wrapping_sub(block.jet_pack_fuel, burned);

            if (block.jet_pack_fuel <= 0) {
                set_state(worm, WormState::IDLE, delivery);
                block.jet_pack_fuel = 0;
            }
        }
    }

    ease_toward(6553, block.thrust_x, 0);
    ease_toward(6553, block.thrust_y, 0);
}

}  // namespace wh::sim
