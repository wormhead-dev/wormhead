// SPDX-License-Identifier: GPL-3.0-or-later
// A frame drawn offscreen and read back, for the tests of what the interface
// draws: a texture in the window's swapchain format, cleared to a colour,
// drawn on as the window's frame is, then copied back once the GPU is done.
#pragma once

#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_pixels.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <vector>

namespace wh::testing {

// A pixel's red, green, blue and alpha, whatever order the texture keeps them in.
using Colour = std::array<std::uint8_t, 4>;

struct Picture {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<Colour> pixels;

    [[nodiscard]] Colour at(std::uint32_t x, std::uint32_t y) const {
        return pixels.at((static_cast<std::size_t>(y) * width) + x);
    }
};

using Draw = std::function<void(const sdl::CommandBuffer& buffer, const sdl::SwapchainTexture& frame)>;

// A `width` by `height` frame cleared to `under`, then drawn on by `draw`.
[[nodiscard]] Picture draw_offscreen(const sdl::GpuDevice& device, const sdl::Window& window, std::uint32_t width,
                                     std::uint32_t height, const SDL_FColor& under, const Draw& draw);

}  // namespace wh::testing
