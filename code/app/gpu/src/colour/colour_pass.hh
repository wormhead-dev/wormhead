// SPDX-License-Identifier: GPL-3.0-or-later
// What the passes of the full-colour picture share: the integer game image
// they draw into and read, how their textures are made, and a pass whose quad
// draws over a whole target.
#pragma once

#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_rect.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string>

namespace wh::gpu {

// The integer full-colour game image: 16 bits a channel, enough for the
// effects to come without clipping between them.
inline constexpr SDL_GPUTextureFormat GAME_IMAGE_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
inline constexpr SDL_GPUTextureUsageFlags GAME_IMAGE_USAGE =
    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;

// The most a channel of the game image holds: its 16 bits where the bloom
// follows, which adds to them, and a screen colour's 8 where it is shown as
// it is.
[[nodiscard]] constexpr std::int32_t most_channel(bool bloom) {
    constexpr std::int32_t FOR_BLOOM = 65535;
    constexpr std::int32_t FOR_SCREEN = 255;
    return bloom ? FOR_BLOOM : FOR_SCREEN;
}

// What makes the picture's textures: SDL_CreateGPUTexture.
using TextureMaker = decltype(&SDL_CreateGPUTexture);

// A texture `width` by `height` pixels of `format` and `usage`.
[[nodiscard]] std::expected<wh::sdl::GPUTexture, std::string> make_texture(SDL_GPUDevice* device, TextureMaker make,
                                                                           SDL_GPUTextureFormat format,
                                                                           SDL_GPUTextureUsageFlags usage,
                                                                           std::int32_t width, std::int32_t height);

// A pass that draws `pipeline`'s quad over `width` by `height` pixels of
// `target`, replacing every pixel it draws.
struct FullPass {
    SDL_GPUTexture* target = nullptr;
    SDL_GPUGraphicsPipeline* pipeline = nullptr;
    std::int32_t width = 0;
    std::int32_t height = 0;
    // The storage textures and buffers its fragment shader reads.
    std::span<SDL_GPUTexture* const> textures{};
    std::span<SDL_GPUBuffer* const> buffers{};
    // Whether the target may take new backing: its old pixels are lost.
    bool cycle = true;
    // Whether the pixels the quad leaves are kept.
    bool load = false;
    // The part of the target the quad may draw, all of it without one.
    const SDL_Rect* scissor = nullptr;
    // Where in the target the quad's `width` by `height` pixels go, at its
    // corner without one.
    const SDL_GPUViewport* viewport = nullptr;
};

// Records `pass` into `commands` with `uniforms` as the bytes of its fragment
// shader's uniform block.
[[nodiscard]] std::expected<void, std::string> draw_full_pass(SDL_GPUCommandBuffer* commands, const FullPass& pass,
                                                              std::span<const std::byte> uniforms);

// The same with `uniforms` as the block itself, a struct of the shader's rows.
template <typename Uniforms>
[[nodiscard]] std::expected<void, std::string> draw_full(SDL_GPUCommandBuffer* commands, const FullPass& pass,
                                                         const Uniforms& uniforms) {
    return draw_full_pass(commands, pass, std::as_bytes(std::span<const Uniforms, 1>(&uniforms, 1)));
}

}  // namespace wh::gpu
