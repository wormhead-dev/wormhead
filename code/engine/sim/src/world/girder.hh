// SPDX-License-Identifier: GPL-3.0-or-later
// Girders: where one fits and what landing one does to the landscape.
// A girder is the cursor's target image of its handle
// (MatchSetup:: target_images), centred on its place.
#pragma once

#include <match/handlers.hh>

#include <wh/sim/state/match_state.hh>

#include <cstdint>

namespace wh::sim {

// Whether the girder of `handle` centred on pixel (x, y) fits for the worm
// `worm`: inside the map (and from logic version 252 above the water),
// within the scheme's girder reach of the worm (across plus down; below
// logic version 31 from the girder's corner), and, unless the scheme lets
// girders overlap, clear of the landscape and of every targetable entity
// (from logic version 484 not those of world list 13). The scratch picture
// WA.exe draws them in is drawing state.
[[nodiscard]] bool girder_fits(MatchState& match, ObjectId worm, std::int32_t handle, std::int32_t x, std::int32_t y);

// The collision part of a picture landed as landscape: `image` centred on pixel (x, y)
// becomes landscape where it is set, inside the landscape's mask. Its art,
// and the rectangle the instant replay restores, are drawing.
void land_image(MatchState& match, const CollisionMask& image, std::int32_t x, std::int32_t y);

// It for a girder: the girder of `handle` centred on pixel (x, y) becomes
// landscape where its picture is not 0. Whether it had a picture.
bool land_girder(MatchState& match, std::int32_t handle, std::int32_t x, std::int32_t y);

// land_girder, and a frontend hears LandImaged.
void place_girder(MatchDelivery& delivery, std::int32_t handle, std::int32_t x, std::int32_t y);

}  // namespace wh::sim
