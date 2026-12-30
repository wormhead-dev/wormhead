// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/shopper_maps.hh>

#include <wh/game/maps/shopper_map.hh>
#include <wh/map_generator/shopper_map.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <thread>
#include <utility>

namespace {

using wh::app::ShopperMaps;
using wh::map_generator::ShopperMapRequest;
using wh::map_generator::ShopperStyle;

constexpr std::uint32_t SEED = 7;

// The map given, once one is.
ShopperMaps::Made made_by(ShopperMaps& maps) {
    constexpr int MOST_WAITS = 60'000;
    for (int wait = 0; wait < MOST_WAITS; ++wait) {
        if (auto made = maps.follow()) {
            return *std::move(made);
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }

    FAIL("the map wasn't made in a minute");
    return {};
}

}  // namespace

TEST_CASE("the Shopper map wanted is made while the frames go on, and given once", "[app]") {
    const ShopperMapRequest wanted{.style = ShopperStyle::FLY, .seed = SEED};
    ShopperMaps maps;
    CHECK_FALSE(maps.follow());
    maps.want(wanted);
    const ShopperMaps::Made made = made_by(maps);
    CHECK(made.map == wanted);
    CHECK(made.land == wh::game::shopper_land(wanted));
    CHECK_FALSE(maps.follow());
}

TEST_CASE("only the Shopper map wanted last is given", "[app]") {
    const ShopperMapRequest last{.style = ShopperStyle::ROOMS, .seed = SEED};
    ShopperMaps maps;
    maps.want({.style = ShopperStyle::FLY, .seed = SEED});
    maps.want({.style = ShopperStyle::CITY, .seed = SEED});
    maps.want(last);
    const ShopperMaps::Made made = made_by(maps);
    CHECK(made.map == last);
    CHECK(made.land == wh::game::shopper_land(last));
    CHECK_FALSE(maps.follow());
}
