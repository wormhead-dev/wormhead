// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::draw_debris -- the landscape entity's background
// debris (drawn at detail 4 and up): each live particle a theme debris sprite
// on the debris parallax layer, moved on from its last step by its velocity and
// the display's place between steps.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>

#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

// One of the landscape entity's particles (0x1C bytes); 16.16 throughout.
struct DebrisParticle {
    math::Fixed x{};
    math::Fixed y{};
    math::Fixed x_velocity{};
    math::Fixed y_velocity{};
    math::Fixed parallax_scale{};    // 1/3, 2/3 or 1; scales the horizontal step
    std::int32_t phase = 0;          // the sprite's animation phase
    std::int32_t fall_rate = 0;      // also the phase's step

    friend constexpr bool operator==(const DebrisParticle&, const DebrisParticle&) = default;
};

struct DebrisScene {
    // The particles, as many as the entity counts.
    std::span<const DebrisParticle> particles{};
    // How far the display has got past the last step.
    std::int32_t between_steps = 0;
    // BackgroundDebrisParallax, the layer's depth for x.
    math::Fixed parallax_depth{};
    // A sudden-death mine was dropped; the debris then draws as sprite 106
    // instead of the theme's debris (622).
    bool sudden_death_mine = false;
};

// The records the debris pushes, in the game's order, into `list`.
void draw_debris(const DebrisScene& scene, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
