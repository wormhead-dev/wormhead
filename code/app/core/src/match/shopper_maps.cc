// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/shopper_maps.hh>

#include <spdlog/spdlog.h>

#include <exception>
#include <expected>
#include <optional>
#include <system_error>
#include <utility>

namespace wh::app {

namespace {

// The map's land, or why not, whatever went wrong: drawing that throws gives
// none.
ShopperMaps::Made make(const ShopperMaps::Draw& draw, const shopper_map_generator::ShopperMapRequest& map) {
    try {
        auto land = draw(map);
        if (!land) {
            return {.map = map, .land = std::unexpected("none drawn plays well")};
        }

        return {.map = map, .land = *std::move(land)};
    } catch (const std::exception& error) {
        return {.map = map, .land = std::unexpected(error.what())};
    }
}

}  // namespace

void ShopperMaps::want(const shopper_map_generator::ShopperMapRequest& map) {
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

void ShopperMaps::start(const shopper_map_generator::ShopperMapRequest& map) {
    try {
        making_.emplace([draw = draw_, map] { return make(draw, map); });
    } catch (const std::system_error& error) {
        spdlog::warn("no thread to make the Shopper map on, so the frames wait for it: {}", error.what());
        made_ = make(draw_, map);
    }
}

}  // namespace wh::app
