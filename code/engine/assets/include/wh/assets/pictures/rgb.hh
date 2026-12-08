// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::Rgb -- one palette colour, as the game files store it: three
// bytes, red first.
#pragma once

#include <cstdint>

namespace wh::assets {

struct Rgb {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;

    friend bool operator==(const Rgb&, const Rgb&) = default;
};

}  // namespace wh::assets
