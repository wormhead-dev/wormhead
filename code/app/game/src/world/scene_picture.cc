// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/game/world/scene_picture.hh>

#include <algorithm>
#include <cstdint>

namespace wh::game {

namespace {

constexpr std::int32_t LEAST_PICTURE_HEIGHT = 540;

}  // namespace

ScenePicture scene_picture(std::int32_t width, std::int32_t height) {
    const std::int32_t scale = std::max(1, height / LEAST_PICTURE_HEIGHT);
    return {.width = std::max(1, (width + scale - 1) / scale),
            .height = std::max(1, (height + scale - 1) / scale),
            .scale = scale};
}

}  // namespace wh::game
