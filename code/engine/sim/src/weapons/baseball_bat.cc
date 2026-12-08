// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/baseball_bat.hh>

#include <weapons/melee.hh>
#include <worms/worm.hh>

#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::int32_t STRIKE_AHEAD = 0x1A0000;
constexpr std::uint32_t BAT_PUFF = 81;  // The game's sprite
constexpr std::int32_t STRIKE_REACH_X = 0x1A0000;
constexpr std::int32_t STRIKE_REACH_Y = 0x1E0000;
// The layers struck: worms standing and moving, swimming, three kinds of
// object and the worms of list 13; from control rules 2 swinging worms, from
// 8 jumping ones.
constexpr std::uint32_t STRUCK_LAYERS = 0x21C4C;

}  // namespace

void swing_bat(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    const MatchState& match = delivery.context();
    const std::int32_t facing = match.objects.get<Worm>(delivery.self()).block.facing;
    const std::uint8_t rules = match.setup.control_rules;
    std::uint32_t layers = STRUCK_LAYERS;
    if (rules >= 2) {
        layers |= 0x20;
    }

    if (rules >= 8) {
        layers |= 0x10;
    }

    strike(delivery, Strike{.x = launch.x + Fixed::from_raw(math::wrapping_mul(facing, STRIKE_AHEAD)),
                            .y = launch.y,
                            .reach_x = STRIKE_REACH_X,
                            .reach_y = STRIKE_REACH_Y,
                            .damage = weapon.options,
                            .dx = math::wrapping_mul(weapon.parameter, launch.speed_x.raw()) / 10,
                            .dy = math::wrapping_mul(weapon.parameter, launch.speed_y.raw()) / 10,
                            .kind = PushKind::BASEBALL_BAT,
                            .layers = layers,
                            .at_rest_only = true,
                            .hit_sound = ids::EffectSample::BASEBALL_BAT_IMPACT,
                            .hit_puff = BAT_PUFF});
}

}  // namespace wh::sim
