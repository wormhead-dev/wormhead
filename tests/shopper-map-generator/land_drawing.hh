// SPDX-License-Identifier: GPL-3.0-or-later
// Small lands written as text in the tests: # is land, anything else is air.
#pragma once

#include <drawing/mask.hh>

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace wh::shopper_map_generator::testing {

inline Mask land_from(const std::vector<std::string_view>& rows) {
    Mask land(static_cast<std::int32_t>(rows.front().size()), static_cast<std::int32_t>(rows.size()));

    for (std::int32_t y = 0; y < land.height(); ++y) {
        for (std::int32_t x = 0; x < land.width(); ++x) {
            land.set(x, y, rows[static_cast<std::size_t>(y)][static_cast<std::size_t>(x)] == '#');
        }
    }

    return land;
}

// The part of a land from (left, top), `width` by `height`, as text.
inline std::vector<std::string> rows_of(const Mask& land, std::int32_t left, std::int32_t top, std::int32_t width,
                                        std::int32_t height) {
    std::vector<std::string> rows;

    for (std::int32_t y = top; y < top + height; ++y) {
        std::string row;

        for (std::int32_t x = left; x < left + width; ++x) {
            row += land.at(x, y) ? '#' : '.';
        }

        rows.push_back(row);
    }

    return rows;
}

}  // namespace wh::shopper_map_generator::testing
