// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

namespace wh::rmlui {

// A picture the app makes for the pages, such as a map: RGBA rows, not
// premultiplied, width * height * 4 bytes.
struct Picture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

}  // namespace wh::rmlui
