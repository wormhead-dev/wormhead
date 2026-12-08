// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::Texture -- one version of a picture's bytes for the GPU,
// known by its id from the frame that uploads it to the frame that retires it.
#pragma once

#include <cstdint>
#include <vector>

namespace wh::renderer::gpu {

enum class TextureId : std::uint32_t {
};

// A blit reads the pixel at column x and row y from y * stride + x, so a
// column past the width reads the next row, as WA.exe's blitters do. A
// dither reads only inside the width and height.
struct Texture {
    TextureId id{};
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t stride = 0;
    std::vector<std::uint8_t> pixels{};
};

}  // namespace wh::renderer::gpu
