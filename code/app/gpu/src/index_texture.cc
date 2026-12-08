// SPDX-License-Identifier: GPL-3.0-or-later
#include <index_texture.hh>

#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>

namespace wh::gpu {

wh::sdl::GPUTexture make_index_texture(SDL_GPUDevice* device, SDL_GPUTextureUsageFlags usage, std::int32_t width,
                                       std::int32_t height) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = INDEX_FORMAT;
    info.usage = usage;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    return {SDL_CreateGPUTexture(device, &info), {.device = device}};
}

}  // namespace wh::gpu
