// SPDX-License-Identifier: GPL-3.0-or-later
// Test helper: a surface's pixels as rows of characters, '.' for index 0 and
// the index's last decimal digit otherwise, so an expected picture can be
// written out in the test as it looks.
#pragma once

#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <string>
#include <vector>

namespace wh::renderer::testing {

inline std::vector<std::string> picture(const IndexedSurface& surface) {
    constexpr int DIGITS = 10;
    std::vector<std::string> rows;

    for (std::int32_t y = 0; y < surface.height(); ++y) {
        std::string row;

        for (std::int32_t x = 0; x < surface.width(); ++x) {
            const std::uint8_t index = surface.at(x, y);
            row += index == 0 ? '.' : static_cast<char>('0' + (index % DIGITS));
        }

        rows.push_back(row);
    }

    return rows;
}

}  // namespace wh::renderer::testing
