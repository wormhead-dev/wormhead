// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/shopper_maps.hh>

#include <wh/game/maps/shopper_map.hh>

#include <spdlog/spdlog.h>

#include <system_error>
#include <utility>

namespace wh::app {

namespace {

ShopperMaps::Made make(const map_generator::ShopperMapRequest& map) {
    return {.map = map, .land = game::shopper_land(map)};
}

}  // namespace

void ShopperMaps::want(const map_generator::ShopperMapRequest& map) {
    made_.reset();
    if (making_) {
        next_ = map;
        return;
    }

    start(map);
}

std::optional<ShopperMaps::Made> ShopperMaps::follow() {
    if (making_ && making_->done()) {
        made_ = making_->take();
        making_.reset();
        if (const auto next = std::exchange(next_, std::nullopt)) {
            made_.reset();
            start(*next);
        }
    }

    return std::exchange(made_, std::nullopt);
}

void ShopperMaps::start(const map_generator::ShopperMapRequest& map) {
    try {
        making_.emplace([map] { return make(map); });
    } catch (const std::system_error& error) {
        spdlog::warn("no thread to make the Shopper map on, so the frames wait for it: {}", error.what());
        made_ = make(map);
    }
}

}  // namespace wh::app
