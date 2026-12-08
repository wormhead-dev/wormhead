// SPDX-License-Identifier: GPL-3.0-or-later
// The holes explosions cut in the landscape. Only
// the collision mask is the simulation's: the same code draws the
// terrain art, the crater's rim and the background, which are drawing
// state.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

// An explosion of `radius` at pixel (x, y) clears a disc of the collision mask. Up to a radius of 100 the disc is one of
// sixteen stencils, of radius 94 * (15 * radius / 100) / 15 + 6 (it builds them); a larger one cuts a disc of its own radius,
// up to 200 (by the rules it is cut down to 100). Only the landscape's clip is cut, and nothing of an indestructible landscape.
void cut_crater(MatchState& match, std::int32_t radius, std::int32_t x, std::int32_t y);

// The landscape's cut: the landscape's cut shape of `type`
// (MatchSetup::landscape_cuts) lands with its hotspot on pixel (x, y) and
// clears the collision mask under it, inside the landscape's clip
// (the landscape's mask, operation 0); nothing of an indestructible
// landscape. Whether it cut.
bool cut_landscape_mask(MatchState& match, std::size_t type, std::int32_t x, std::int32_t y);

// cut_landscape_mask, and a frontend hears LandCut to cut the art and its rim.
void cut_landscape(MatchDelivery& delivery, std::size_t type, std::int32_t x, std::int32_t y);

// Whether the cut shape of `type`, landing as
// cut_landscape lands it, covers any landscape pixel.
[[nodiscard]] bool cut_meets_landscape(MatchState& match, std::size_t type, std::int32_t x, std::int32_t y);

// The rows the filled circle fills for a circle of
// `radius`: row k above and below the centre, for k below the radius, spans
// |dx| < half_width(radius, k); a row whose half width is 0 is left empty.
[[nodiscard]] std::int32_t half_width(std::int32_t radius, std::int32_t row);

}  // namespace wh::sim
