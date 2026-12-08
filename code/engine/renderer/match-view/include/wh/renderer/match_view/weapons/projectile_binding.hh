// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of a weapon's projectile from a wh-sim
// match: what its drawing (ProjectileScene) and its off-map pointer
// (ProjectilePointerScene) take from the projectile's state, the shot it flies
// by, the match and the place it is drawn at (`drawn`, its entity block as the
// draw-time advance leaves it, or as it is when its handler does not advance
// it).
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/objects/objects.hh>
#include <wh/renderer/match_view/weapons/projectile_draw.hh>
#include <wh/sim/events/shown_only.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/projectile.hh>
#include <wh/sim/state/settings_block.hh>

namespace wh::renderer::match_view {

// Whether the projectile's message RENDER advances it before drawing: a targetable
// shot not held back, or a walking shot in the air.
[[nodiscard]] bool projectile_drawn_ahead(const sim::Projectile& shot);

// What a walking shot off its feet (flying or landed) adds to the frame's lean:
// the view's centre less its place as drawn, both 16.16; nothing for any other
// shot.
[[nodiscard]] std::int32_t projectile_lean(const sim::Projectile& shot, const sim::EntityBlock& drawn,
                                           math::Fixed view_x);

// The sprite's first phase, as the shot is made: the launch's speeds and a 25th
// of its place, kept to a word.
[[nodiscard]] std::int32_t first_projectile_phase(const sim::Projectile& shot);

// The shot's sprite turned in the match (ShotSpun).
void spin_projectile(ProjectileLook& look, const sim::ShotSpun& spun);

// Message PRESENTATION: a look of spin mode 3 rolls on by a hundredth of its speed across
// and 0xCCC, kept to a word; a walking shot only while it walks above the
// water.
void roll_projectile(ProjectileLook& look, const sim::Projectile& shot);

// What a shot's drawing reads.
[[nodiscard]] ProjectileScene projectile_scene(const sim::MatchState& match, const sim::Projectile& shot,
                                               const sim::EntityBlock& drawn, const HudLook& look,
                                               const ObjectLabels& labels);

// Whether the shot's pointer is drawn: not once the shot's drowning has been
// handled
[[nodiscard]] bool projectile_pointed_at(const sim::Projectile& shot);

// What the shot's pointer reads.
[[nodiscard]] ProjectilePointerScene projectile_pointer_scene(const sim::MatchState& match, const sim::Projectile& shot,
                                                              const sim::EntityBlock& drawn,
                                                              const sim::SettingsBlock& settings, const HudLook& look);

}  // namespace wh::renderer::match_view
