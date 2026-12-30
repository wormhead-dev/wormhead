// SPDX-License-Identifier: GPL-3.0-or-later
// The Shopper maps the Map editor asks for, made one at a time on a thread of
// their own, since drawing one that plays well takes frames.
#pragma once

#include <wh/game/maps/shopper_map.hh>
#include <wh/shopper_map_generator/shopper_map.hh>
#include <wh/utils/background.hh>

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::app {

class ShopperMaps {
public:
    // What draws a map's land, none when its seed gave none.
    using Draw =
        std::function<std::optional<std::vector<std::uint8_t>>(const shopper_map_generator::ShopperMapRequest&)>;

    // What was made: the map's land, or why there is none.
    struct Made {
        shopper_map_generator::ShopperMapRequest map;
        std::expected<std::vector<std::uint8_t>, std::string> land;
    };

    explicit ShopperMaps(Draw draw = game::shopper_land) : draw_(std::move(draw)) {}

    // The map to make next; one asked for before it and not made yet is
    // dropped.
    void want(const shopper_map_generator::ShopperMapRequest& map);
    // The map wanted last, once it is made: given once.
    [[nodiscard]] std::optional<Made> follow();

private:
    void start(const shopper_map_generator::ShopperMapRequest& map);

    Draw draw_;
    std::optional<shopper_map_generator::ShopperMapRequest> next_;  // after the one being made
    std::optional<utils::Background<Made>> making_;
    // Made here when no thread started.
    std::optional<Made> made_;
};

}  // namespace wh::app
