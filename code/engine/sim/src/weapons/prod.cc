// SPDX-License-Identifier: GPL-3.0-or-later
#include <weapons/prod.hh>

#include <weapons/melee.hh>
#include <weapons/weapon_settings.hh>
#include <worms/worm.hh>

#include <wh/math/angle.hh>
#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::sim {

namespace {

using math::Fixed;

constexpr std::int32_t STRIKE_AHEAD = 0x60000;
constexpr std::int32_t STRIKE_REACH = 0xC0000;
// The layers struck: worms standing and moving, swimming and the worms of
// list 11; from control rules 2 swinging worms, from 8 jumping ones.
constexpr std::uint32_t STRUCK_LAYERS = 0xC4C;

}  // namespace

void prod(MatchDelivery& delivery, const WeaponDef& weapon, const LaunchParams& launch) {
    const MatchState& match = delivery.context();
    const std::int32_t facing = match.objects.get<Worm>(delivery.self()).block.facing;
    const ProdSettings prod_settings = weapon_settings<ProdSettings>(weapon);
    const std::int32_t degrees = prod_settings.degrees;
    const math::Angle angle{static_cast<std::uint16_t>(Fixed::from_int(degrees).raw() / 360)};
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
                            .reach_x = STRIKE_REACH,
                            .reach_y = STRIKE_REACH,
                            .damage = prod_settings.damage,
                            .dx = math::wrapping_mul(
                                facing, math::wrapping_mul(prod_settings.strength, math::sine(angle).raw()) / 10),
                            .dy = math::wrapping_mul(prod_settings.strength, math::cosine(angle).raw()) / -10,
                            .kind = PushKind::PROD,
                            .layers = layers,
                            .at_rest_only = true});
}

}  // namespace wh::sim
