// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/zoom_canvas.hh>

#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/messages.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::gpu {

namespace {

// Drawn on as a screen, and read by the blit.
constexpr SDL_GPUTextureUsageFlags CANVAS_USAGE = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;

// The picture's spare pixels each side.
constexpr std::int32_t SPARE = 1;

// A side of the view: the picture's, with its spare pixels, and the crop of
// it drawn `times` as large that spreads over the screen's, centred.
struct Side {
    std::int32_t picture = 0;
    std::int32_t first = 0;
    std::int32_t last = 0;
};

Side side(std::int32_t screen, double scale, std::int32_t times) {
    const auto picture = static_cast<std::int32_t>(std::ceil(screen / scale)) + (2 * SPARE);
    const std::int32_t drawn = picture * times;
    const std::int32_t crop = std::min(drawn, static_cast<std::int32_t>(std::lround(screen * times / scale)));
    const std::int32_t first = (drawn - crop) / 2;
    return {.picture = picture, .first = first, .last = first + crop};
}

}  // namespace

wh::sdl::PixelSize zoom_canvas_size(const wh::sdl::PixelSize& screen, double most_scale) {
    // Each whole scale's views draw the most at the scale just past the one
    // before.
    const auto most_times = static_cast<std::int32_t>(std::ceil(most_scale));
    wh::sdl::PixelSize most{.width = 0, .height = 0};
    for (std::int32_t times = 2; times <= most_times; ++times) {
        const auto drawn = [&](std::int32_t side) {
            return (((side + times - 2) / (times - 1)) + (2 * SPARE)) * times;
        };
        most.width = std::max(most.width, drawn(screen.width));
        most.height = std::max(most.height, drawn(screen.height));
    }

    return most;
}

ZoomView zoom_view(const wh::sdl::PixelSize& screen, double scale) {
    if (!(scale > 1.0) || screen.width <= 0 || screen.height <= 0) {
        return {.picture = screen,
                .times = 1,
                .crop = {.left = 0, .top = 0, .right = screen.width, .bottom = screen.height}};
    }

    const auto times = static_cast<std::int32_t>(std::ceil(scale));
    const Side across = side(screen.width, scale, times);
    const Side down = side(screen.height, scale, times);
    return {.picture = {.width = across.picture, .height = down.picture},
            .times = times,
            .crop = {.left = across.first, .top = down.first, .right = across.last, .bottom = down.last}};
}

std::expected<ZoomCanvas, std::string> ZoomCanvas::create(const wh::sdl::GpuDevice& device,
                                                          SDL_GPUTextureFormat format) {
    if (!SDL_GPUTextureSupportsFormat(device.get(), format, SDL_GPU_TEXTURETYPE_2D, CANVAS_USAGE)) {
        return std::unexpected("the GPU cannot draw on and read a picture in the screen's format");
    }

    return ZoomCanvas(device.get(), format);
}

std::expected<wh::sdl::SwapchainTexture, std::string> ZoomCanvas::canvas(SDL_GPUCommandBuffer* commands,
                                                                         const wh::sdl::PixelSize& size) {
    if (size.width <= 0 || size.height <= 0) {
        return std::unexpected("a canvas needs a width and a height");
    }

    const auto width = static_cast<std::uint32_t>(size.width);
    const auto height = static_cast<std::uint32_t>(size.height);
    if (!texture_ || width != width_ || height != height_) {
        texture_.reset();
        SDL_GPUTextureCreateInfo info{};
        info.type = SDL_GPU_TEXTURETYPE_2D;
        info.format = format_;
        info.usage = CANVAS_USAGE;
        info.width = width;
        info.height = height;
        info.layer_count_or_depth = 1;
        info.num_levels = 1;
        wh::sdl::GPUTexture made{SDL_CreateGPUTexture(device_, &info), {.device = device_}};
        if (!made) {
            return std::unexpected(wh::sdl::last_error());
        }

        // A new texture holds whatever its memory held.
        SDL_GPUColorTargetInfo cleared{};
        cleared.texture = made.get();
        cleared.load_op = SDL_GPU_LOADOP_CLEAR;
        cleared.store_op = SDL_GPU_STOREOP_STORE;
        if (!wh::sdl::RenderPass(SDL_BeginGPURenderPass(commands, &cleared, 1, nullptr))) {
            return std::unexpected(wh::sdl::last_error());
        }

        texture_ = std::move(made);
        width_ = width;
        height_ = height;
    }

    return wh::sdl::SwapchainTexture{.texture = texture_.get(), .width = width_, .height = height_};
}

void ZoomCanvas::show(SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen,
                      const renderer::ClipRect& wanted) const {
    if (!texture_ || screen.texture == nullptr) {
        return;
    }

    const renderer::ClipRect crop{.left = std::max(wanted.left, 0),
                                  .top = std::max(wanted.top, 0),
                                  .right = std::min(wanted.right, static_cast<std::int32_t>(width_)),
                                  .bottom = std::min(wanted.bottom, static_cast<std::int32_t>(height_))};
    if (crop.right <= crop.left || crop.bottom <= crop.top) {
        return;
    }

    SDL_GPUBlitInfo blit{};
    blit.source.texture = texture_.get();
    blit.source.x = static_cast<std::uint32_t>(crop.left);
    blit.source.y = static_cast<std::uint32_t>(crop.top);
    blit.source.w = static_cast<std::uint32_t>(crop.right - crop.left);
    blit.source.h = static_cast<std::uint32_t>(crop.bottom - crop.top);
    blit.destination.texture = screen.texture;
    blit.destination.w = screen.width;
    blit.destination.h = screen.height;
    // The whole screen is drawn over.
    blit.load_op = SDL_GPU_LOADOP_DONT_CARE;
    blit.filter = SDL_GPU_FILTER_LINEAR;
    SDL_BlitGPUTexture(commands, &blit);
}

}  // namespace wh::gpu
