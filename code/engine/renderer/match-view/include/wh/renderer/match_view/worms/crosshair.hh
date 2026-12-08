// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's crosshair: while a worm aims, the crosshair eased
// toward its aim between steps and 80 pixels out at full ramp; while it
// charges, the power trail; and with the team's laser sight, for the weapons
// that use it, the dotted line along the aim in its place.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/effects/debris_pool.hh>
#include <wh/sim/state/weapon_def.hh>
#include <wh/sim/state/worm_state.hh>

#include <cstdint>

namespace wh::renderer::match_view {

// The weapon the worm holds (its definition).
struct CrosshairWeapon {
    sim::AimStyle aim_style = sim::AimStyle::NONE;
    std::int32_t type = 0;     // sim::AimedType or sim::InPlaceType, by the aim style
    std::int32_t options = 0;  // an aimed weapon's sim::FiringMode
};

struct CrosshairScene {
    math::Fixed x{};
    math::Fixed y{};
    bool holds_weapon = false;
    bool aiming = false;
    sim::WormState state = sim::WormState::IDLE;
    bool turn_active = false;      // its turn is under way
    std::int32_t ramp = 0;         // 16.16: how far out the crosshair is
    std::int32_t shown_angle = 0;  // eased toward the aim
    std::int32_t aim_angle = 0;    // 0x20000 a half turn
    std::int32_t facing = 0;       // negative left
    std::uint8_t facing_right = 0;
    std::int32_t power = 0;        // 16.16
    std::int32_t colour = 0;       // the team's crosshair
    bool laser_sight_held_off = false;    // below logic version 484 it keeps the laser sight off
    CrosshairWeapon weapon{};
    std::int32_t between_frames = 0;
    std::int32_t logic_version = 0;
    bool laser_sight = false;      // the team's flags, bit 2
    bool team_shown = false;       // the team is seen on this machine
    std::uint32_t frame = 0;
    std::int32_t water_level = 0;
    std::int32_t dot_fill = 0;
    std::int32_t dot_outline = 0;
};

// What the crosshair keeps from the last step (outside the match's stream): the
// frame's fraction it started easing at, and the ramp, shown angle and facing
// before the step.
struct CrosshairLook {
    std::int32_t eased_from = 0x10000;  // 1.0 until the first draw
    std::int32_t last_ramp = 0;
    std::int32_t last_angle = 0;
    std::int32_t last_facing = 0;
    std::uint8_t last_facing_right = 0;
};

// The step's half of the crosshair, while the worm aims with a weapon held:
// before it eases the ramp and the shown angle, it keeps them and the facing.
void keep_crosshair_look(CrosshairLook& look, std::int32_t ramp, std::int32_t shown_angle, std::int32_t facing,
                         std::uint8_t facing_right);

// The crosshair's drawing.
void draw_crosshair(const CrosshairScene& worm, CrosshairLook& look, const LandProbe& land, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
