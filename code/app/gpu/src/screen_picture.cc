// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/screen_picture.hh>

#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/messages.hh>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::gpu {

namespace {

// A pass draws on the picture, and a lens reads it.
constexpr SDL_GPUTextureUsageFlags USAGE = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;

}  // namespace

std::expected<ScreenPicture, std::string> ScreenPicture::create(const wh::sdl::GpuDevice& device,
                                                                SDL_GPUTextureFormat format, std::int32_t width,
                                                                std::int32_t height) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("a picture of the screen needs pixels");
    }

    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, format, SDL_GPU_TEXTURETYPE_2D, USAGE)) {
        return std::unexpected("the GPU cannot draw on the screen's format and read it too");
    }

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = USAGE;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    // The copies halve down to one pixel.
    info.num_levels = static_cast<std::uint32_t>(std::bit_width(static_cast<std::uint32_t>(std::max(width, height))));
    wh::sdl::GPUTexture texture(SDL_CreateGPUTexture(gpu, &info), {.device = gpu});
    if (!texture) {
        return std::unexpected(wh::sdl::last_error());
    }

    return ScreenPicture(std::move(texture), width, height);
}

void ScreenPicture::finish(SDL_GPUCommandBuffer* commands) const {
    // A picture of one pixel has no smaller copy.
    if (std::max(width_, height_) > 1) {
        SDL_GenerateMipmapsForGPUTexture(commands, texture_.get());
    }
}

}  // namespace wh::gpu
