// SPDX-License-Identifier: GPL-3.0-or-later
// The Shopper maps the Map editor asks for, made one at a time on a thread of
// their own, since drawing one that plays well takes frames.
#pragma once

#include <wh/map_generator/shopper_map.hh>
#include <wh/utils/background.hh>

#include <cstdint>
#include <optional>
#include <vector>

namespace wh::app {

class ShopperMaps {
public:
    // What was made: the map's land (game::shopper_land), or none when its
    // seed gave none.
    struct Made {
        map_generator::ShopperMapRequest map;
        std::optional<std::vector<std::uint8_t>> land;
    };

    // The map to make next; one asked for before it and not made yet is
    // dropped.
    void want(const map_generator::ShopperMapRequest& map);
    // The map wanted last, once it is made: given once.
    [[nodiscard]] std::optional<Made> follow();

private:
    void start(const map_generator::ShopperMapRequest& map);

    std::optional<map_generator::ShopperMapRequest> next_;  // after the one being made
    std::optional<utils::Background<Made>> making_;
    // Made here when no thread started.
    std::optional<Made> made_;
};

}  // namespace wh::app
