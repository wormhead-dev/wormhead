// SPDX-License-Identifier: GPL-3.0-or-later
// The 4x4 dot WA.exe stamps for the outlined dot and along the two-colour line:
// a 2x2 core and the eight pixels around it, each list in the order WA.exe
// plots it.
#pragma once

#include <array>
#include <cstdint>

namespace wh::renderer {

struct PixelOffset {
    std::int32_t x;
    std::int32_t y;
};

inline constexpr std::array<PixelOffset, 8> DOT_OUTLINE{
    {{0, -1}, {1, -1}, {-1, 0}, {2, 0}, {-1, 1}, {2, 1}, {0, 2}, {1, 2}}};

inline constexpr std::array<PixelOffset, 4> DOT_CORE{{{0, 0}, {1, 0}, {0, 1}, {1, 1}}};

}  // namespace wh::renderer
