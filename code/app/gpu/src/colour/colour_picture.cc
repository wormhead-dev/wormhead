// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/colour_picture.hh>

#include <colour/light_words.hh>
#include <colour/particle_words.hh>
#include <packing.hh>
#include <palette_rows.hh>
#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/renderer/gpu/effects.hh>
#include <wh/sdl/messages.hh>

#include <algorithm>
#include <array>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::Bloom;
using renderer::gpu::EffectInputs;
using renderer::gpu::Lighting;
using wh::sdl::GPUBuffer;
using wh::sdl::GPUPipeline;
using wh::sdl::last_error;

// resolve.hlsl's and present_image.hlsl's uniform blocks, as std140 and HLSL
// both lay them out: rows of four words.
struct ResolveUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
    std::array<std::uint32_t, 4> light_rig{};
    std::array<std::uint32_t, 4> light_limits{};
    std::array<std::int32_t, 4> particle_count{};
    std::array<std::uint32_t, 4> fade{};
};

struct PresentImageUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
};

// The layer values resolve.hlsl reads.
static_assert(std::to_underlying(renderer::gpu::Layer::BACK) == 0);
static_assert(std::to_underlying(renderer::gpu::Layer::WATER_SHADOW) == 4);

// A whole fade, as the palette's fade counts one.
constexpr std::int32_t WHOLE_FADE = 0x10000;

}  // namespace

ColourPicture::ColourPicture(SDL_GPUDevice* device, SDL_GPUTextureFormat format)
    : device_(device)
    , format_(format)
    , lights_(device)
    , particles_(device)
    , bloom_(device)
    , cascades_(device) {}

std::expected<void, std::string> ColourPicture::ensure() {
    if (resolve_) {
        return {};
    }

    if (!SDL_GPUTextureSupportsFormat(device_, GAME_IMAGE_FORMAT, SDL_GPU_TEXTURETYPE_2D, GAME_IMAGE_USAGE)) {
        return std::unexpected("the GPU cannot draw and read the integer game image");
    }

    GPUPipeline resolve = make_pipeline(device_, shaders::QUAD_VS, shaders::RESOLVE_PS, GAME_IMAGE_FORMAT);
    if (!resolve) {
        return std::unexpected(last_error());
    }

    GPUPipeline present = make_pipeline(device_, shaders::QUAD_VS, shaders::PRESENT_IMAGE_PS, format_);
    if (!present) {
        return std::unexpected(last_error());
    }

    SDL_GPUBufferCreateInfo buffer_info{};
    buffer_info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
    buffer_info.size = static_cast<std::uint32_t>(sizeof(std::uint32_t));
    GPUBuffer empty(SDL_CreateGPUBuffer(device_, &buffer_info), {.device = device_});
    if (!empty) {
        return std::unexpected(last_error());
    }

    resolve_ = std::move(resolve);
    present_ = std::move(present);
    empty_ = std::move(empty);
    return {};
}

std::expected<void, std::string> ColourPicture::fit_image(std::int32_t width, std::int32_t height) {
    if (image_ && image_width_ == width && image_height_ == height) {
        return {};
    }

    auto made = make_texture(device_, make_texture_, GAME_IMAGE_FORMAT, GAME_IMAGE_USAGE, width, height);
    if (!made) {
        return std::unexpected(std::move(made.error()));
    }

    image_ = std::move(*made);
    image_width_ = width;
    image_height_ = height;
    bloom_.forget_image();
    return {};
}

void ColourPicture::give_up(std::string reason) {
    error_ = std::move(reason);
    image_.reset();
    resolve_.reset();
    present_.reset();
    empty_.reset();
    lights_.reset();
    particles_.reset();
    bloom_.reset();
    cascades_.reset();
}

std::expected<bool, std::string> ColourPicture::draw(const wh::sdl::CommandBuffer& commands,
                                                     const wh::sdl::SwapchainTexture& screen,
                                                     const renderer::ClipRect& place, const GPURenderer& renderer,
                                                     const renderer::Palette& palette, const FrameEffects& effects) {
    SDL_GPUCommandBuffer* recorded = commands.get();
    const std::int32_t width = renderer.width();
    const std::int32_t height = renderer.height();
    // Until the first render pass, a failure gives the picture up and leaves
    // the palette path usable, a completed copy pass or not. Once a render
    // pass starts, errors are the caller's.
    const auto given_up = [&](std::string reason) -> std::expected<bool, std::string> {
        give_up(std::move(reason));
        return false;
    };
    if (auto ready = ensure(); !ready) {
        return given_up(std::move(ready.error()));
    }

    const renderer::gpu::Style& style = effects.style;
    const std::optional<Bloom> look = bloom_look(style.bloom);
    // The ordinary game image and bloom grid are allocated before the
    // optional radiance cascades, so a tight allocation budget fails GI and
    // still draws the full-colour picture.
    if (auto fitted = fit_image(width, height); !fitted) {
        return given_up(std::move(fitted.error()));
    }

    if (look) {
        if (auto prepared = bloom_.prepare(width, height, *look, make_texture_); !prepared) {
            return given_up(std::move(prepared.error()));
        }
    }

    const EffectInputs none;
    const EffectInputs& inputs = effects.inputs != nullptr ? *effects.inputs : none;

    // The radiance cascades run when asked, unless they could not be
    // prepared: the full-colour path still draws the picture with the
    // cascades' ambient lighting instead.
    const bool cascades =
        effects.global_illumination && cascades_.prepare(commands, width, height, inputs.sky, make_texture_);

    // The cascades read the style's lighting for their ambient light when it
    // is there, or the frame's own global lighting. The resolve keeps the
    // style's lighting unless the cascades replace it, and takes the
    // cascades' lighting when they were asked for and could not run.
    const Lighting cascade_lighting =
        effects.global_illumination && style.lighting ? *style.lighting : effects.global_lighting;
    std::optional<Lighting> resolve_lighting;
    if (!effects.global_illumination) {
        resolve_lighting = style.lighting;
    } else if (!cascades) {
        resolve_lighting = cascade_lighting;
    }

    ResolveUniforms resolving{.image = {width, height, most_channel(look.has_value()), 0},
                              .shadow = shadow_row(style.drop_shadow),
                              .palette = palette_rows(palette)};
    resolving.fade = {static_cast<std::uint32_t>(std::clamp(inputs.fade.screen_flash, 0, WHOLE_FADE)),
                      static_cast<std::uint32_t>(std::clamp(inputs.fade.to_black, 0, WHOLE_FADE)), 0, 0};
    LightWords lights;
    if (resolve_lighting || cascades) {
        lights = pack_lights(inputs.lights, width, height, lights_.words());
        if (resolve_lighting) {
            // The ambient light, the background's share, and the lights in
            // the storage buffer.
            resolving.light_rig = lighting_rig(*resolve_lighting);
            resolving.light_limits = {lighting_most(*resolve_lighting), static_cast<std::uint32_t>(lights.count), 1,
                                      lights.records_offset};
        }

        if (auto uploaded = lights_.upload(recorded, make_buffer_); !uploaded) {
            return given_up(std::move(uploaded.error()));
        }
    }

    std::array<std::int32_t, 4> particle_row{};
    if (style.particles && !inputs.particles.empty()) {
        const ParticleWords particles = pack_particles(inputs.particles, width, height, particles_.words());
        if (particles.count != 0) {
            if (auto uploaded = particles_.upload(recorded, make_buffer_); !uploaded) {
                return given_up(std::move(uploaded.error()));
            }

            particle_row = {static_cast<std::int32_t>(particles.count),
                            static_cast<std::int32_t>(std::min(style.particles->strength, WHOLE_COLOUR)),
                            static_cast<std::int32_t>(particles.records_offset), 0};
            // The cascades draw the particles themselves, over what they lit.
            if (!cascades) {
                resolving.particle_count = particle_row;
            }
        }
    }

    const std::array<SDL_GPUTexture*, 3> planes{renderer.indices(), renderer.layers(), renderer.casts()};
    const std::array<SDL_GPUBuffer*, 2> resolve_buffers{
        resolving.particle_count.at(0) == 0 ? empty_.get() : particles_.buffer(),
        resolving.light_limits.at(1) == 0 ? empty_.get() : lights_.buffer()};
    if (auto done = draw_full(recorded,
                              {.target = image_.get(),
                               .pipeline = resolve_.get(),
                               .width = width,
                               .height = height,
                               .textures = planes,
                               .buffers = resolve_buffers},
                              resolving);
        !done) {
        return std::unexpected(std::move(done.error()));
    }

    SDL_GPUTexture* picture = image_.get();
    if (cascades) {
        auto lit =
            cascades_.draw(commands, {.image = image_.get(),
                                      .layers = renderer.layers(),
                                      .casts = renderer.casts(),
                                      .lights = lights,
                                      .light_words = lights.count == 0 ? empty_.get() : lights_.buffer(),
                                      .particles = particle_row,
                                      .particle_words = particle_row.at(0) == 0 ? empty_.get() : particles_.buffer(),
                                      .lighting = cascade_lighting,
                                      .fade = resolving.fade,
                                      .bloom = look.has_value()});
        if (!lit) {
            return std::unexpected(std::move(lit.error()));
        }

        picture = *lit;
    }

    if (look) {
        auto bloomed = bloom_.draw(recorded,
                                   {.picture = picture,
                                    .layers = renderer.layers(),
                                    .width = width,
                                    .height = height,
                                    .radiometric = cascades},
                                   *look);
        if (!bloomed) {
            return std::unexpected(std::move(bloomed.error()));
        }

        picture = *bloomed;
    }

    SDL_GPUColorTargetInfo target{};
    target.texture = screen.texture;
    target.load_op = SDL_GPU_LOADOP_LOAD;
    target.store_op = SDL_GPU_STOREOP_STORE;
    const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(recorded, &target, 1, nullptr));
    if (!pass) {
        return std::unexpected(last_error());
    }

    const QuadUniforms quad{
        .area = {place.left, place.top, place.right, place.bottom},
        .target = {static_cast<std::int32_t>(screen.width), static_cast<std::int32_t>(screen.height), 0, 0}};
    // The placed rectangle and the game image's size.
    const PresentImageUniforms uniforms{
        .shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
        .image = {width, height, 0, 0}};
    SDL_BindGPUGraphicsPipeline(pass.get(), present_.get());
    SDL_BindGPUFragmentStorageTextures(pass.get(), 0, &picture, 1);
    SDL_PushGPUVertexUniformData(recorded, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
    SDL_PushGPUFragmentUniformData(recorded, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
    SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    return true;
}

}  // namespace wh::gpu
