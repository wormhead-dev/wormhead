// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::ZoomCanvas -- a picture shown at any size over the
// screen, smoothly and still sharp: a presenter draws it a whole number of
// times as large on the canvas, nearest, and a part of the canvas is
// spread over the whole screen, linear, so each edge between the picture's
// pixels blends over about one of the screen's (zoom_view). The canvas is
// the size the largest view of the screen draws (zoom_canvas_size), about
// twice the screen a side, so a zoom that eases makes it once; a screen
// resized while zoomed makes it again at each new size. A pass that
// filtered the picture sharply as it showed it would need none.
#pragma once

#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::gpu {

// What a scale asks of a screen: the picture drawn for it, `times` as large
// on the canvas, and the crop of the canvas spread over the whole screen.
// The picture has a spare pixel each side, so the screen's edges blend with
// pixels drawn, never past them. At a whole scale the crop is the screen's
// size, shown as it is.
struct ZoomView {
    wh::sdl::PixelSize picture;
    std::int32_t times = 1;
    renderer::ClipRect crop;
};

// The view of `screen` at `scale` of its pixels a side to each of the
// picture's. At 1 or less, or on a screen without pixels, the picture is
// the screen's size, once, cropped whole.
[[nodiscard]] ZoomView zoom_view(const wh::sdl::PixelSize& screen, double scale);

// The most a view of `screen` draws at any scale up to `most_scale`.
[[nodiscard]] wh::sdl::PixelSize zoom_canvas_size(const wh::sdl::PixelSize& screen, double most_scale);

class ZoomCanvas {
public:
    // A canvas on `device`, which outlives it, in screens' `format` (the
    // swapchain's), holding no texture yet.
    [[nodiscard]] static std::expected<ZoomCanvas, std::string> create(const wh::sdl::GpuDevice& device,
                                                                       SDL_GPUTextureFormat format);

    // The canvas, `size` pixels, as a screen a presenter draws on: made
    // again when it was another size, and then cleared, by `commands`, to
    // transparent black. Its pixels past those of the last draw hold what
    // they held. Kept at one size, the crops of it are filtered alike
    // whatever was drawn before.
    [[nodiscard]] std::expected<wh::sdl::SwapchainTexture, std::string> canvas(SDL_GPUCommandBuffer* commands,
                                                                               const wh::sdl::PixelSize& size);

    // `crop` of the canvas, cut to the canvas, over the whole of `screen`,
    // filtered, recorded into `commands`. A screen without a texture or a
    // crop without pixels shows nothing.
    void show(SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen,
              const renderer::ClipRect& crop) const;

    // The canvas's texture let go, until it is asked for again.
    void release() { texture_.reset(); }

private:
    ZoomCanvas(SDL_GPUDevice* device, SDL_GPUTextureFormat format)
        : device_(device)
        , format_(format)
        , texture_(nullptr, {.device = device}) {}

    SDL_GPUDevice* device_;
    SDL_GPUTextureFormat format_;
    wh::sdl::GPUTexture texture_;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
};

}  // namespace wh::gpu
