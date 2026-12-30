// SPDX-License-Identifier: GPL-3.0-or-later
// Where crates land on a map. The game picks any place where a crate's box is
// clear, each as likely as the next, but never above open water; the crate
// then falls. So a spot gets as many crates as there are free places above it.
#pragma once

#include <drawing/mask.hh>

#include <cstdint>
#include <vector>

namespace wh::shopper_map_generator {

struct CrateLanding {
    std::int32_t x = 0;  // the crate's middle
    std::int32_t y = 0;  // the land it stands on
    std::int64_t crates = 0;
};

struct CrateLandings {
    std::vector<CrateLanding> spots;  // by x, then by y
    std::int64_t crates = 0;          // all that land
    std::int64_t over_water = 0;      // places above open water
};

[[nodiscard]] CrateLandings find_crate_landings(const Mask& land);

// How many crates each ledge gets, most first. A ledge is made of spots in
// neighbouring columns with nearly the same height.
[[nodiscard]] std::vector<std::int64_t> crates_by_ledge(const CrateLandings& landings);

}  // namespace wh::shopper_map_generator
