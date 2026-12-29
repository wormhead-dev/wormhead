// SPDX-License-Identifier: GPL-3.0-or-later
#include <worms/worm_parachute.hh>

#include <teams/team_effects.hh>
#include <turn/shot_policy.hh>
#include <turn/turn_policy.hh>
#include <weapons/traits.hh>
#include <world/entities.hh>
#include <worms/worm.hh>
#include <worms/worm_actions.hh>
#include <worms/worm_weapons.hh>

#include <wh/math/wrapping.hh>

#include <cstdint>

namespace wh::sim {

void open_parachute(Worm& worm, MatchDelivery& delivery) {
    MatchState& match = delivery.context();
    WormBlock& block = worm.block;
    if (!turn_policy(match).shots().shot_available(match, block.team, weapon_kind(block.weapon))) {
        return;
    }

    block.aim_shown = 0;
    block.weapon_power = {};
    block.burst_shots = 1;
    block.burst_length = 1;
    set_state(worm, WormState::PARACHUTE, delivery);
    ++block.shots;
    static_cast<void>(fire(worm, delivery));
    weapon_put_away(worm, delivery);
}

void open_held_parachute(Worm& worm, MatchDelivery& delivery) {
    const WormBlock& block = worm.block;
    const WeaponDef* const weapon = weapon_in_hand(worm, delivery.context());
    if (weapon == nullptr || block.has_turn == 0 || block.turn_ending != 0) {
        return;
    }

    if (weapon->aim_style == AimStyle::IN_PLACE && in_place_type(*weapon) == InPlaceType::PARACHUTE) {
        open_parachute(worm, delivery);
    }
}

void parachute_keys(Worm& worm, MatchDelivery& delivery) {
    const WormBlock& block = worm.block;
    const std::int32_t push = felt_gravity(delivery.context()) / 2;
    // A held key is 1: its push is the half gravity masked by its negation.
    const auto pushed = [push](std::uint32_t towards, std::uint32_t away) {
        return math::wrapping_sub(static_cast<std::int32_t>(static_cast<std::uint32_t>(push) & (0u - towards)),
                                  static_cast<std::int32_t>(static_cast<std::uint32_t>(push) & (0u - away)));
    };
    impulse(delivery, delivery.self(), pushed(block.right_held, block.left_held),
            pushed(block.down_held, block.up_held), 0);
}

}  // namespace wh::sim
