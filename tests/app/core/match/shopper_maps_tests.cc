// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/shopper_maps.hh>

#include <wh/game/maps/shopper_map.hh>
#include <wh/shopper_map_generator/shopper_map.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <thread>
#include <utility>
#include <vector>

namespace {

using wh::app::ShopperMaps;
using wh::shopper_map_generator::ShopperMapRequest;
using wh::shopper_map_generator::ShopperStyle;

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
    CHECK(made.land.value() == wh::game::shopper_land(wanted));
    CHECK_FALSE(maps.follow());
}

TEST_CASE("a Shopper map no land comes from is given with the reason, and the next one is made", "[app]") {
    const ShopperMapRequest none{.style = ShopperStyle::CITY, .seed = 1};
    const ShopperMapRequest broken{.style = ShopperStyle::CITY, .seed = 2};
    const std::vector<std::uint8_t> land{1, 2, 3};
    ShopperMaps maps([&](const ShopperMapRequest& map) -> std::optional<std::vector<std::uint8_t>> {
        if (map == broken) {
            throw std::runtime_error("no memory left");
        }

        return map == none ? std::nullopt : std::optional(land);
    });
    maps.want(none);
    CHECK(made_by(maps).land.error_or("a land") == "none drawn plays well");
    maps.want(broken);
    const ShopperMaps::Made made = made_by(maps);
    CHECK(made.map == broken);
    CHECK(made.land.error_or("a land") == "no memory left");
    maps.want({.style = ShopperStyle::CITY, .seed = 3});
    CHECK(made_by(maps).land.value() == land);
}

TEST_CASE("only the Shopper map wanted last is given", "[app]") {
    const ShopperMapRequest last{.style = ShopperStyle::ROOMS, .seed = SEED};
    ShopperMaps maps;
    maps.want({.style = ShopperStyle::FLY, .seed = SEED});
    maps.want({.style = ShopperStyle::CITY, .seed = SEED});
    maps.want(last);
    const ShopperMaps::Made made = made_by(maps);
    CHECK(made.map == last);
    CHECK(made.land.value() == wh::game::shopper_land(last));
    CHECK_FALSE(maps.follow());
}
