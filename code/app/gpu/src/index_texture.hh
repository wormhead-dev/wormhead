// SPDX-License-Identifier: GPL-3.0-or-later
// The textures of palette indices the GPU renderer draws into and a CPU
// picture is copied into, which the presenter turns into colours.
#pragma once

#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>

namespace wh::gpu {

inline constexpr SDL_GPUTextureFormat INDEX_FORMAT = SDL_GPU_TEXTUREFORMAT_R8_UINT;
// D3D12 cannot sample an R8_UINT texture, so a pass reads it as a storage
// texture.
inline constexpr SDL_GPUTextureUsageFlags INDEX_READ = SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;

// A `width` by `height` index texture for `usage`; null when the device
// makes none.
[[nodiscard]] wh::sdl::GPUTexture make_index_texture(SDL_GPUDevice* device, SDL_GPUTextureUsageFlags usage,
                                                     std::int32_t width, std::int32_t height);

}  // namespace wh::gpu
