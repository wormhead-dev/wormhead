// SPDX-License-Identifier: GPL-3.0-or-later
#include <pipelines.hh>

#include <cstdint>
#include <span>

namespace wh::gpu {

namespace {

using wh::sdl::GPUPipeline;
using wh::sdl::GPUShader;

// The code in the first format the device takes of DXIL, SPIR-V and MSL.
GPUShader make_shader(SDL_GPUDevice* device, const shaders::ShaderCode& code, SDL_GPUShaderStage stage) {
    const SDL_GPUShaderFormat formats = SDL_GetGPUShaderFormats(device);
    SDL_GPUShaderCreateInfo info{};
    std::span<const std::uint8_t> bytes = code.msl;
    info.format = SDL_GPU_SHADERFORMAT_MSL;
    if ((formats & SDL_GPU_SHADERFORMAT_DXIL) != 0) {
        bytes = code.dxil;
        info.format = SDL_GPU_SHADERFORMAT_DXIL;
    } else if ((formats & SDL_GPU_SHADERFORMAT_SPIRV) != 0) {
        bytes = code.spirv;
        info.format = SDL_GPU_SHADERFORMAT_SPIRV;
    }

    info.code = bytes.data();
    info.code_size = bytes.size();
    info.entrypoint = code.entry;
    info.stage = stage;
    info.num_samplers = code.samplers;
    info.num_storage_textures = code.storage_textures;
    info.num_storage_buffers = code.storage_buffers;
    info.num_uniform_buffers = code.uniform_buffers;
    return {SDL_CreateGPUShader(device, &info), {.device = device}};
}

}  // namespace

GPUPipeline make_pipeline(SDL_GPUDevice* device, const shaders::ShaderCode& vertex, const shaders::ShaderCode& fragment,
                          SDL_GPUTextureFormat format, const SDL_GPUColorTargetBlendState& blend) {
    SDL_GPUColorTargetDescription target{};
    target.format = format;
    target.blend_state = blend;
    return make_pipeline(device, vertex, fragment, std::span(&target, 1));
}

GPUPipeline make_pipeline(SDL_GPUDevice* device, const shaders::ShaderCode& vertex, const shaders::ShaderCode& fragment,
                          std::span<const SDL_GPUColorTargetDescription> targets) {
    const GPUShader vertex_shader = make_shader(device, vertex, SDL_GPU_SHADERSTAGE_VERTEX);
    const GPUShader fragment_shader = make_shader(device, fragment, SDL_GPU_SHADERSTAGE_FRAGMENT);
    if (!vertex_shader || !fragment_shader) {
        return {nullptr, {.device = device}};
    }

    SDL_GPUGraphicsPipelineCreateInfo info{};
    info.vertex_shader = vertex_shader.get();
    info.fragment_shader = fragment_shader.get();
    info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
    info.rasterizer_state.fill_mode = SDL_GPU_FILLMODE_FILL;
    info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
    info.target_info.color_target_descriptions = targets.data();
    info.target_info.num_color_targets = static_cast<std::uint32_t>(targets.size());
    return {SDL_CreateGPUGraphicsPipeline(device, &info), {.device = device}};
}

}  // namespace wh::gpu
