// SPDX-License-Identifier: GPL-3.0-or-later
// Generates maps for Shopper, the scheme in which players rope to a crate,
// attack and hide. Every map is drawn from its seed alone, then measured by
// the bounds real maps of the same style keep; a map outside them is drawn
// again, so a seed always gives the same map on every machine.
#pragma once

#include <wh/shopper_map_generator/land_picture.hh>

#include <cstdint>
#include <optional>
#include <utility>

namespace wh::shopper_map_generator {

enum class ShopperStyle : std::uint8_t {
    CITY,       // buildings and streets under a roof
    ROOMS,      // thin walls that grow from the frame and from each other
    PLATFORMS,  // long shelves on several levels, with big pieces between them
    FLY,        // a tall thing in the middle under an open sky, to fly over
};

inline constexpr std::int32_t SHOPPER_STYLE_COUNT = std::to_underlying(ShopperStyle::FLY) + 1;

struct ShopperMapRequest {
    ShopperStyle style = ShopperStyle::CITY;
    std::uint64_t seed = 0;
    // Most seeds need one or two; none of 1,600 tried needed more than eight.
    std::uint32_t attempts = 24;

    bool operator==(const ShopperMapRequest&) const = default;
};

// The seed's map, or nothing when no attempt kept the style's bounds.
[[nodiscard]] std::optional<LandPicture> generate_shopper_map(const ShopperMapRequest& request);

}  // namespace wh::shopper_map_generator
