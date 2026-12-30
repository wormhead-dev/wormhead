// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's Shopper maps as the game takes them: a drawn map, whose file
// holds its land, since the game's own generator doesn't make it.
#pragma once

#include <wh/shopper_map_generator/shopper_map.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

// The land of the map `wanted` names, as a drawn map's file holds it: the
// `ltri_picture` of assets::write_drawn_thm. None when the seed gives no map
// that plays well, which none tried did.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> shopper_land(
    const shopper_map_generator::ShopperMapRequest& wanted);

}  // namespace wh::game
