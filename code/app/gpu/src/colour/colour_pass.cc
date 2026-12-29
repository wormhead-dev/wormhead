// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/colour_pass.hh>

#include <pipelines.hh>

#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/messages.hh>

namespace wh::gpu {

using wh::sdl::GPUTexture;
using wh::sdl::last_error;

std::expected<GPUTexture, std::string> make_texture(SDL_GPUDevice* device, TextureMaker make,
                                                    SDL_GPUTextureFormat format, SDL_GPUTextureUsageFlags usage,
                                                    std::int32_t width, std::int32_t height) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = usage;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    GPUTexture made(make(device, &info), {.device = device});
    if (!made) {
        return std::unexpected(last_error());
    }

    return made;
}

std::expected<void, std::string> draw_full_pass(SDL_GPUCommandBuffer* commands, const FullPass& pass,
                                                std::span<const std::byte> uniforms) {
    SDL_GPUColorTargetInfo target{};
    target.texture = pass.target;
    target.load_op = pass.load ? SDL_GPU_LOADOP_LOAD : SDL_GPU_LOADOP_DONT_CARE;
    target.store_op = SDL_GPU_STOREOP_STORE;
    target.cycle = pass.cycle;
    const wh::sdl::RenderPass drawing(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
    if (!drawing) {
        return std::unexpected(last_error());
    }

    const QuadUniforms quad{.area = {0, 0, pass.width, pass.height}, .target = {pass.width, pass.height, 0, 0}};
    SDL_BindGPUGraphicsPipeline(drawing.get(), pass.pipeline);
    if (!pass.textures.empty()) {
        SDL_BindGPUFragmentStorageTextures(drawing.get(), 0, pass.textures.data(),
                                           static_cast<std::uint32_t>(pass.textures.size()));
    }

    if (!pass.buffers.empty()) {
        SDL_BindGPUFragmentStorageBuffers(drawing.get(), 0, pass.buffers.data(),
                                          static_cast<std::uint32_t>(pass.buffers.size()));
    }

    if (pass.scissor != nullptr) {
        SDL_SetGPUScissor(drawing.get(), pass.scissor);
    }

    if (pass.viewport != nullptr) {
        SDL_SetGPUViewport(drawing.get(), pass.viewport);
    }

    SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
    SDL_PushGPUFragmentUniformData(commands, 0, uniforms.data(), static_cast<std::uint32_t>(uniforms.size()));
    SDL_DrawGPUPrimitives(drawing.get(), QUAD_VERTICES, 1, 0, 0);
    return {};
}

}  // namespace wh::gpu
