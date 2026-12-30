// SPDX-License-Identifier: GPL-3.0-or-later
// Draws a seed's maps one after another until one keeps its style's bounds.
#include <wh/shopper_map_generator/shopper_map.hh>

#include <drawing/mask.hh>
#include <measures/land_measures.hh>
#include <measures/style_bounds.hh>
#include <shopper_draw.hh>

#include <wh/math/random_source.hh>

#include <cstdint>
#include <optional>

namespace wh::shopper_map_generator {

namespace {

// The attempts' seeds, of those derived from a map's.
constexpr std::uint64_t ATTEMPT_PURPOSE = 4;

}  // namespace

std::optional<LandPicture> generate_shopper_map(const ShopperMapRequest& request) {
    for (std::uint32_t attempt = 0; attempt < request.attempts; ++attempt) {
        const Mask land =
            draw_shopper_map(request.style, math::RandomSource::derive(request.seed, ATTEMPT_PURPOSE, attempt));

        if (keeps_style_bounds(LandMeasures(land), request.style)) {
            return LandPicture{.pixels = land.cells()};
        }
    }

    return std::nullopt;
}

}  // namespace wh::shopper_map_generator
