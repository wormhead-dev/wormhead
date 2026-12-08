// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::game {

// The size of a world's picture, in its own pixels, for a screen.
struct ScenePicture {
    std::int32_t width = 0;
    std::int32_t height = 0;
    // How many of the screen's pixels a pixel of the picture covers, across
    // and down.
    std::int32_t scale = 1;
};

// The picture for a screen `width` by `height` pixels: the screen divided
// by a whole number, at least 540 rows high when the screen is, so a 1080p
// screen draws at 2x and the menu's clouds are about as big as WA's at 640
// by 480. Rounded up, so the picture shown at `scale` covers the screen;
// the last column and row may hang past it.
[[nodiscard]] ScenePicture scene_picture(std::int32_t width, std::int32_t height);

}  // namespace wh::game
