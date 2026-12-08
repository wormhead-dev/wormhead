// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <functional>
#include <variant>

namespace wh::game {

// Which of the display driver's backends draws a world: the SDL backend,
// whose ops the GPU draws, or the CPU backend, which draws the pixels at
// once, as WA.exe does.
enum class DrawBackend : std::uint8_t {
    SDL,
    CPU,
};

// A world's frame as its backend drew it: the SDL backend's ops, which must
// reach the GPU, or the CPU backend's pixels, which the world holds until it
// draws its next frame.
using WorldPixels = std::variant<renderer::gpu::FrameOps, std::reference_wrapper<const renderer::IndexedSurface>>;

}  // namespace wh::game
