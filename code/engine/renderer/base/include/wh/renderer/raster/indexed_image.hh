// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::IndexedImage -- an owned 8-bit picture: a text image the HUD
// drew, a sprite frame, a sky strip.
#pragma once

#include <wh/renderer/raster/image_view.hh>

#include <cstdint>
#include <vector>

namespace wh::renderer {

struct IndexedImage {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t stride = 0;
    std::vector<std::uint8_t> pixels{};

    [[nodiscard]] ImageView view() const {
        return {.width = width, .height = height, .stride = stride, .pixels = pixels};
    }
};

}  // namespace wh::renderer
