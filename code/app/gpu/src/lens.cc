// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/lens.hh>

#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/messages.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::gpu {

namespace {

using wh::sdl::GPUPipeline;
using wh::sdl::GPUSampler;
using wh::sdl::last_error;

// lens.hlsl's uniform block, as std140 and HLSL both lay it out: rows of
// four numbers.
struct LensUniforms {
    std::array<float, 4> sizes{};   // the screen's width and height, then the picture's
    std::array<float, 4> middle{};  // the screen's middle, x and y, how far its corners lie from it, 0
    std::array<float, 4> shape{};   // zoom, bulge, the blur's radius in the picture's pixels, the colours' split
    std::array<float, 4> hole{};    // the opening's edge, its rim's width, how much of the picture shows, 0
};

constexpr float HALF = 0.5F;
// Every smaller copy a picture has may be read.
constexpr float SMALLEST_COPY = 32.0F;

// The picture over the screen by how much of it the shader says shows, the
// screen's alpha left as it is.
constexpr SDL_GPUColorTargetBlendState over() {
    SDL_GPUColorTargetBlendState state{};
    state.enable_blend = true;
    state.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
    state.dst_color_blendfactor = SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return state;
}

constexpr SDL_GPUColorTargetBlendState OVER = over();

}  // namespace

std::expected<Lens, std::string> Lens::create(const wh::sdl::GpuDevice& device, SDL_GPUTextureFormat format) {
    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET)) {
        return std::unexpected("the GPU cannot draw into the screen's format");
    }

    GPUPipeline pipeline = make_pipeline(gpu, shaders::QUAD_VS, shaders::LENS_PS, format, OVER);
    if (!pipeline) {
        return std::unexpected(last_error());
    }

    SDL_GPUSamplerCreateInfo info{};
    info.min_filter = SDL_GPU_FILTER_LINEAR;
    info.mag_filter = SDL_GPU_FILTER_LINEAR;
    info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
    // Past the picture's edge, the edge's own pixels.
    info.address_mode_u = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.address_mode_v = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.address_mode_w = SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
    info.max_lod = SMALLEST_COPY;
    GPUSampler sampler(SDL_CreateGPUSampler(gpu, &info), {.device = gpu});
    if (!sampler) {
        return std::unexpected(last_error());
    }

    return Lens(std::move(pipeline), std::move(sampler));
}

std::expected<void, std::string> Lens::draw(SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen,
                                            const ScreenPicture& picture, const Shape& shape) const {
    if (screen.texture == nullptr) {
        return {};
    }

    SDL_GPUColorTargetInfo target{};
    target.texture = screen.texture;
    target.load_op = SDL_GPU_LOADOP_LOAD;
    target.store_op = SDL_GPU_STOREOP_STORE;
    const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
    if (!pass) {
        return std::unexpected(last_error());
    }

    const auto width = static_cast<std::int32_t>(screen.width);
    const auto height = static_cast<std::int32_t>(screen.height);
    const QuadUniforms quad{.area = {0, 0, width, height}, .target = {width, height, 0, 0}};
    const float middle_x = static_cast<float>(width) * HALF;
    const float middle_y = static_cast<float>(height) * HALF;
    const auto picture_height = static_cast<float>(picture.height());
    const LensUniforms uniforms{
        .sizes = {static_cast<float>(width), static_cast<float>(height), static_cast<float>(picture.width()),
                  picture_height},
        .middle = {middle_x, middle_y, std::hypot(middle_x, middle_y), 0.0F},
        .shape = {shape.zoom, shape.bulge, shape.blur * picture_height, shape.split},
        .hole = {shape.opening, shape.rim, shape.shown, 0.0F},
    };
    const SDL_GPUTextureSamplerBinding read{.texture = picture.texture(), .sampler = sampler_.get()};
    SDL_BindGPUGraphicsPipeline(pass.get(), pipeline_.get());
    SDL_BindGPUFragmentSamplers(pass.get(), 0, &read, 1);
    SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
    SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
    SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    return {};
}

}  // namespace wh::gpu
