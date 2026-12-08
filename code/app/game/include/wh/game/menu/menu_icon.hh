// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <vector>

namespace wh::game {

// A picture a menu page shows beside its controls, in RGBA, top row first.
struct MenuIcon {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> rgba;

    friend bool operator==(const MenuIcon&, const MenuIcon&) = default;
};

}  // namespace wh::game
