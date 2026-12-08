// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of five small kinds from a wh-sim match:
// the Longbow's arrow (ArrowScene, drawn where the draw-time advance leaves
// it), a gas cloud (a scatter ring), a background decor sprite, a strike's
// carrier and the Dragon Ball, the last four drawn from their own state.
#pragma once

#include <wh/renderer/match_view/effects/drifters.hh>
#include <wh/renderer/match_view/weapons/weapon_entities.hh>
#include <wh/sim/state/air_strike.hh>
#include <wh/sim/state/arrow.hh>
#include <wh/sim/state/decor.hh>
#include <wh/sim/state/dragon_ball.hh>
#include <wh/sim/state/entity_base.hh>
#include <wh/sim/state/gas_cloud.hh>
#include <wh/sim/state/match_state.hh>

namespace wh::renderer::match_view {

// What the arrow's drawing reads.
[[nodiscard]] ArrowScene arrow_scene(const sim::MatchState& match, const sim::Arrow& arrow,
                                     const sim::EntityBlock& drawn);

// What the gas cloud's message RENDER reads: logic versions 84..131 add its rise to
// its fall before it moves.
[[nodiscard]] ScatterRing gas_cloud_ring(const sim::MatchState& match, const sim::GasCloud& cloud);

// What the decor's message RENDER reads.
[[nodiscard]] Decor decor_sprite(const sim::Decor& decor);

// What a strike's message RENDER reads, `between_steps` the share of a step gone:
// the carrier's sprite is the weapon's own, which wh-sim keeps as one_by_one; a
// strike without one drops everything as it is called in and is gone unseen.
[[nodiscard]] ClusterDropScene air_strike_carrier(const sim::AirStrike& strike, std::int32_t between_steps);

// What the Dragon Ball's message RENDER reads.
[[nodiscard]] LevelFlyerScene dragon_ball_flyer(const sim::DragonBall& ball, std::int32_t between_steps);

}  // namespace wh::renderer::match_view
