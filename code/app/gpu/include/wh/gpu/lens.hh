// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Lens -- a ScreenPicture shown over the screen through a lens at
// the screen's middle: the whole picture larger, its middle larger again
// than its rim, blurred, its colours split apart toward the rim, and open at
// the middle, where the screen keeps what it holds. WORMHEAD's own: the menu
// a match loads from opens this way over the match, and the menu a match
// goes back to closes in this way over it.
#pragma once

#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <expected>
#include <string>
#include <utility>

namespace wh::gpu {

class Lens {
public:
    // How the picture shows. Distances from the screen's middle count in
    // parts of the way to its corners: 0 the middle, 1 a corner.
    struct Shape {
        // How many times larger the picture shows at the screen's corners.
        float zoom = 1.0F;
        // How much larger again it shows at the middle: 0 no larger, and
        // toward 1 without end, 1 / (1 - bulge) times.
        float bulge = 0.0F;
        // The blur's radius as a part of the picture's height: 0 sharp.
        float blur = 0.0F;
        // How much smaller the picture's red shows than its green, and how
        // much larger its blue: 0 none, 0.01 a hundredth.
        float split = 0.0F;
        // How far from the middle the picture is open, the screen showing
        // what it holds: nothing of the picture `rim` inside this distance,
        // all of it from this distance on. 0 with any rim is not open at all.
        float opening = 0.0F;
        float rim = 1.0F;
        // How much of the picture shows where it isn't open: 1 covers the
        // screen, 0 leaves it as it is.
        float shown = 1.0F;
    };

    // The lens on `device`, which outlives it, for screens of `format`.
    [[nodiscard]] static std::expected<Lens, std::string> create(const wh::sdl::GpuDevice& device,
                                                                 SDL_GPUTextureFormat format);

    // `picture`, finished, shown as `shape` says over the whole of `screen`,
    // recorded into `commands`. A picture of another size than the screen
    // is stretched over it. A screen without a texture (a minimised
    // window's) draws nothing. The screen's alpha stays as it is.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const ScreenPicture& picture, const Shape& shape) const;

private:
    Lens(wh::sdl::GPUPipeline pipeline, wh::sdl::GPUSampler sampler)
        : pipeline_(std::move(pipeline))
        , sampler_(std::move(sampler)) {}

    wh::sdl::GPUPipeline pipeline_;
    // Reads the picture between its pixels and between its smaller copies.
    wh::sdl::GPUSampler sampler_;
};

}  // namespace wh::gpu
