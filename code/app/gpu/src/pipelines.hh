// SPDX-License-Identifier: GPL-3.0-or-later
// What the renderer's passes share: their pipelines, made from the compiled
// shaders, and the quad they draw over an area of their target.
#pragma once

#include <shader_code.hh>

#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <span>

namespace wh::gpu {

// Two triangles.
constexpr std::uint32_t QUAD_VERTICES = 6;

// quad_vs's, op_quad_vs's and pixel_vs's uniform block (ops.hlsl), as std140
// and HLSL both lay it out: rows of four words.
struct QuadUniforms {
    std::array<std::int32_t, 4> area{};    // left, top, right, bottom
    std::array<std::int32_t, 4> target{};  // width, height, a run's first pixel, the layer the op draws
};

// Triangles drawn into one target of `format`, each pixel replaced, or put
// together with the one under it as `blend` says; null when the device takes
// neither shader.
[[nodiscard]] wh::sdl::GPUPipeline make_pipeline(SDL_GPUDevice* device, const shaders::ShaderCode& vertex,
                                                 const shaders::ShaderCode& fragment, SDL_GPUTextureFormat format,
                                                 const SDL_GPUColorTargetBlendState& blend = {});

// Triangles drawn into `targets`, as each one's description says.
[[nodiscard]] wh::sdl::GPUPipeline make_pipeline(SDL_GPUDevice* device, const shaders::ShaderCode& vertex,
                                                 const shaders::ShaderCode& fragment,
                                                 std::span<const SDL_GPUColorTargetDescription> targets);

}  // namespace wh::gpu
