// SPDX-License-Identifier: GPL-3.0-or-later
// Follows the free places of every column down to the land, and joins the
// spots into ledges.
#include <measures/crate_landings.hh>

#include <measures/land_regions.hh>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <vector>

namespace wh::shopper_map_generator {

namespace {

// Two columns' spots are one ledge up to this difference in height.
constexpr std::int32_t LEDGE_STEP = 6;

}  // namespace

CrateLandings find_crate_landings(const Mask& land) {
    const Mask places = places_for(land, CRATE_BOX);
    CrateLandings landings;

    for (std::int32_t x = 0; x < places.width(); ++x) {
        std::int64_t free = 0;

        for (std::int32_t y = 0; y < places.height(); ++y) {
            if (places.at(x, y)) {
                ++free;
            } else if (free > 0) {
                landings.spots.push_back({.x = x + CRATE_BOX.width / 2, .y = y - 1 + CRATE_BOX.height, .crates = free});
                landings.crates += free;
                free = 0;
            }
        }

        landings.over_water += free;
    }

    return landings;
}

std::vector<std::int64_t> crates_by_ledge(const CrateLandings& landings) {
    std::vector<std::int64_t> ledges;
    std::vector<CrateLanding> before;  // the ledges the last column left open
    std::vector<CrateLanding> here;
    const auto close = [&](std::vector<CrateLanding>& open) {
        for (const CrateLanding& ledge : open) {
            ledges.push_back(ledge.crates);
        }

        open.clear();
    };
    std::int32_t column = 0;

    for (const CrateLanding& spot : landings.spots) {
        if (spot.x != column) {
            close(before);
            before.swap(here);

            if (spot.x != column + 1) {
                close(before);
            }

            column = spot.x;
        }

        const auto same = std::ranges::find_if(
            before, [&](const CrateLanding& ledge) { return std::abs(ledge.y - spot.y) <= LEDGE_STEP; });
        CrateLanding ledge = spot;

        if (same != before.end()) {
            ledge.crates += same->crates;
            before.erase(same);
        }

        here.push_back(ledge);
    }

    close(before);
    close(here);
    std::ranges::sort(ledges, std::ranges::greater{});
    return ledges;
}

}  // namespace wh::shopper_map_generator
