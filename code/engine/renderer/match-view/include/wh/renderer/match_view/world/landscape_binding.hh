// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of the landscape entity from a wh-sim
// match: what its drawing (LandscapeScene), its presentation tick
// (LandscapeTick), its setup (LandscapeViewSetup) and its debris' push
// (DebrisBlast) take from the match's state, and what they take from the
// display and the theme instead (LandscapeLook), which the match does not hold.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/world/landscape_draw.hh>
#include <wh/renderer/match_view/world/landscape_view.hh>
#include <wh/renderer/resolve/camera.hh>
#include <wh/sim/events/explosion_effects.hh>
#include <wh/sim/state/landscape_entity.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <span>

namespace wh::renderer::match_view {

// What the landscape's drawing reads that is the display's, the theme's or
// the [Options]'s rather than the match's.
struct LandscapeLook {
    // The detail level.
    std::int32_t detail = 0;
    // The sky gradient's picture.
    renderer::ImageId sky_gradient{};
    // The flat sky's colour, and the water's.
    std::int32_t backdrop_colour = 0;
    std::int32_t water_colour = 0;
    // [Options]: DisableSmoothBackgroundGradient,
    // DisableBackgroundGradientParallax, CaptureTransparentPNGs and
    // BackgroundDebrisParallax.
    bool sky_in_bands = false;
    bool sky_fixed = false;
    bool transparent_capture = false;
    math::Fixed debris_parallax{};
};

// The match's landscape entity (tag 28), or nothing before it is built.
[[nodiscard]] const sim::LandscapeEntity* find_landscape(const sim::MatchState& match);

// The camera's floor (recomputed whenever the water moves): 160 pixels below
// the water, no higher than 768 below the map's top; from logic version 287
// pinned at 0x7FD70000 when its whole part plus 40 leaves 16 bits.
[[nodiscard]] math::Fixed camera_floor(const sim::MatchState& match);

// The setup's inputs: the display and the map's from the match, the gradient's
// column from the theme's picture.
[[nodiscard]] LandscapeViewSetup landscape_view_setup(const sim::MatchState& match,
                                                      std::span<const std::uint8_t> sky_gradient_column);

// The presentation tick's inputs (message PRESENTATION), from the match as the last
// step left it.
[[nodiscard]] LandscapeTick landscape_tick(const sim::MatchState& match, const sim::LandscapeEntity& landscape,
                                           const LandscapeLook& look);

// The drawing's inputs (message RENDER): the entity's, the view's and the match's,
// with the display's place between steps.
[[nodiscard]] LandscapeScene landscape_scene(const sim::MatchState& match, const sim::LandscapeEntity& landscape,
                                             const LandscapeView& view, const LandscapeLook& look,
                                             std::int32_t between_steps);

// The debris' push from an explosion the match reports (messages EXPLOSION and
// 118, which push it from detail 3), with the camera the last frame placed.
[[nodiscard]] DebrisBlast debris_blast(const sim::MatchState& match, const sim::ExplosionEffects& effects,
                                       const LandscapeLook& look, const renderer::Camera& camera);

}  // namespace wh::renderer::match_view
