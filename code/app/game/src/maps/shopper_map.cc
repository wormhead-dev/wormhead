// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/maps/shopper_map.hh>

#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/shopper_map_generator/land_picture.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::game {

std::optional<std::vector<std::uint8_t>> shopper_land(const shopper_map_generator::ShopperMapRequest& wanted) {
    return shopper_map_generator::generate_shopper_map(wanted).transform(
        [](const shopper_map_generator::LandPicture& land) {
            return assets::ltri::encode(assets::CLASSIC_MAP_WIDTH, land.pixels);
        });
}

}  // namespace wh::game
