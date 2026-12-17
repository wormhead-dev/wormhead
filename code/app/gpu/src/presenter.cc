// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/presenter.hh>

#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/sdl/messages.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace wh::gpu {

namespace {

using renderer::gpu::Blend;
using renderer::gpu::DropShadow;
using renderer::gpu::EffectInputs;
using renderer::gpu::Light;
using renderer::gpu::Lighting;
using renderer::gpu::Particle;
using wh::sdl::GPUBuffer;
using wh::sdl::GPUPipeline;
using wh::sdl::GPUTexture;
using wh::sdl::last_error;

// present.hlsl's and resolve.hlsl's uniform blocks, as std140 and HLSL both
// lay them out: rows of four words.
constexpr std::size_t COLOURS_A_ROW = 4;
constexpr std::size_t PALETTE_ROWS = std::tuple_size_v<renderer::Palette> / COLOURS_A_ROW;
static_assert(PALETTE_ROWS * COLOURS_A_ROW == std::tuple_size_v<renderer::Palette>);

using PaletteRows = std::array<std::array<std::uint32_t, COLOURS_A_ROW>, PALETTE_ROWS>;

struct PresentUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
};

using LightPlaces = std::array<std::array<std::int32_t, 4>, renderer::gpu::MOST_LIGHTS>;
using LightColours = std::array<std::array<std::uint32_t, 4>, renderer::gpu::MOST_LIGHTS>;

struct ResolveUniforms {
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
    std::array<std::uint32_t, 4> light_rig{};
    std::array<std::uint32_t, 4> light_limits{};
    LightPlaces light_places{};
    LightColours light_colours{};
    std::array<std::int32_t, 4> particle_count{};
};

struct PresentImageUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
};

// The integer full-colour game image: 16 bits a channel, enough for the
// effects to come without clipping between them.
constexpr SDL_GPUTextureFormat GAME_IMAGE_FORMAT = SDL_GPU_TEXTUREFORMAT_R16G16B16A16_UINT;
constexpr SDL_GPUTextureUsageFlags GAME_IMAGE_USAGE =
    SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_GRAPHICS_STORAGE_READ;

constexpr std::uint32_t WHOLE_COLOUR = 256;
constexpr std::uint32_t GREEN_SHIFT = 8;
constexpr std::uint32_t BLUE_SHIFT = 16;

// The layer values present.hlsl and resolve.hlsl read.
static_assert(std::to_underlying(renderer::gpu::Layer::BACK) == 0);
static_assert(std::to_underlying(renderer::gpu::Layer::WATER_SHADOW) == 4);

constexpr assets::Rgb BLACK{.red = 0, .green = 0, .blue = 0};
constexpr assets::Rgb WHITE{.red = 0xFF, .green = 0xFF, .blue = 0xFF};

// The shader writes every pixel of the place, so a clear index takes two
// draws of it, put together with the screen. The first multiplies the screen
// by white under the clear pixels and by black under the others; the second
// adds black to the clear pixels and their colours to the others. Neither
// changes the screen's alpha.
constexpr SDL_GPUColorTargetBlendState blend(SDL_GPUBlendFactor source, SDL_GPUBlendFactor screen) {
    SDL_GPUColorTargetBlendState state{};
    state.enable_blend = true;
    state.src_color_blendfactor = source;
    state.dst_color_blendfactor = screen;
    state.color_blend_op = SDL_GPU_BLENDOP_ADD;
    state.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
    state.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
    state.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
    return state;
}

constexpr SDL_GPUColorTargetBlendState COVER = blend(SDL_GPU_BLENDFACTOR_DST_COLOR, SDL_GPU_BLENDFACTOR_ZERO);
constexpr SDL_GPUColorTargetBlendState ADD = blend(SDL_GPU_BLENDFACTOR_ONE, SDL_GPU_BLENDFACTOR_ONE);

PaletteRows palette_rows(const renderer::Palette& palette) {
    PaletteRows rows{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        const assets::Rgb& colour = palette[index];
        rows.at(index / COLOURS_A_ROW).at(index % COLOURS_A_ROW) =
            static_cast<std::uint32_t>(colour.red) | (static_cast<std::uint32_t>(colour.green) << GREEN_SHIFT) |
            (static_cast<std::uint32_t>(colour.blue) << BLUE_SHIFT);
    }

    return rows;
}

// The fragment uniforms that show a `width` by `height` target through
// `palette` over `place`, with `shadow` if there is one.
PresentUniforms present_uniforms(const renderer::ClipRect& place, std::int32_t width, std::int32_t height,
                                 const renderer::Palette& palette, const std::optional<DropShadow>& shadow) {
    PresentUniforms uniforms{
        .shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
        .image = {width, height, 0, 0},
        .palette = palette_rows(palette),
    };
    if (shadow) {
        uniforms.shadow = {shadow->right, shadow->down, static_cast<std::int32_t>(std::min(shadow->kept, WHOLE_COLOUR)),
                           1};
    }

    return uniforms;
}

// The resolve pass's uniforms: the game image's size, the drop shadow and
// the palette.
ResolveUniforms resolve_uniforms(std::int32_t width, std::int32_t height, const renderer::Palette& palette,
                                 const std::optional<DropShadow>& shadow) {
    ResolveUniforms uniforms{
        .image = {width, height, 0, 0},
        .palette = palette_rows(palette),
    };
    if (shadow) {
        uniforms.shadow = {shadow->right, shadow->down, static_cast<std::int32_t>(std::min(shadow->kept, WHOLE_COLOUR)),
                           1};
    }

    return uniforms;
}

// The full-colour present pass's uniforms: the placed rectangle and the game
// image's size.
PresentImageUniforms present_image_uniforms(const renderer::ClipRect& place, std::int32_t width, std::int32_t height) {
    return {.shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
            .image = {width, height, 0, 0}};
}

// The resolve pass's lighting uniforms: the ambient light, the background's
// share, the lights shown and their places.
void light_uniforms(ResolveUniforms& resolving, const Lighting& lighting, std::span<const Light> lights) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t BRIGHTEST = 1024;
    const std::size_t shown = std::min(lights.size(), renderer::gpu::MOST_LIGHTS);
    resolving.light_rig = {std::clamp(lighting.ambient.at(0), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::clamp(lighting.ambient.at(1), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::clamp(lighting.ambient.at(2), renderer::gpu::LEAST_AMBIENT, WHOLE),
                           std::min(lighting.back_share, WHOLE)};
    resolving.light_limits = {std::clamp(lighting.most, WHOLE, BRIGHTEST), static_cast<std::uint32_t>(shown), 1, 0};

    for (std::size_t index = 0; index < shown; ++index) {
        const Light& light = lights[index];
        resolving.light_places.at(index) = {
            std::clamp(light.x, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND),
            std::clamp(light.y, -renderer::gpu::LIGHT_CENTRE_BOUND, renderer::gpu::LIGHT_CENTRE_BOUND),
            std::clamp(light.radius, 0, renderer::gpu::MOST_LIGHT_RADIUS),
            static_cast<std::int32_t>(std::min(light.strength, WHOLE))};
        resolving.light_colours.at(index) = {light.colour.red, light.colour.green, light.colour.blue, 0};
    }
}

// The particle storage buffer's bytes for `particles`, held to the
// specification's limits, one 16-byte record each.
std::vector<std::uint32_t> particle_words(std::span<const Particle> particles) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::uint32_t BLEND_SHIFT = 8;
    constexpr std::uint32_t STRENGTH_SHIFT = 16;
    const std::span<const Particle> drawn = particles.first(std::min(particles.size(), renderer::gpu::MOST_PARTICLES));
    std::vector<std::uint32_t> words;
    words.reserve(drawn.size() * 4);

    for (const Particle& particle : drawn) {
        const auto radius =
            static_cast<std::uint32_t>(std::clamp(particle.radius, 1, renderer::gpu::MOST_PARTICLE_RADIUS));
        const std::uint32_t blend = particle.blend == Blend::ADD ? 1U : 0U;
        words.push_back(static_cast<std::uint32_t>(
            std::clamp(particle.x, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND)));
        words.push_back(static_cast<std::uint32_t>(
            std::clamp(particle.y, -renderer::gpu::PARTICLE_CENTRE_BOUND, renderer::gpu::PARTICLE_CENTRE_BOUND)));
        words.push_back(radius | (blend << BLEND_SHIFT) | (std::min(particle.strength, WHOLE) << STRENGTH_SHIFT));
        words.push_back(std::uint32_t{particle.colour.red} | (std::uint32_t{particle.colour.green} << GREEN_SHIFT) |
                        (std::uint32_t{particle.colour.blue} << BLUE_SHIFT));
    }

    return words;
}

}  // namespace

std::expected<Presenter, std::string> Presenter::create(const wh::sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                        std::optional<std::uint8_t> clear) {
    // The shader writes the palette's colours as they are: an sRGB, a 10-bit
    // or a floating point screen would show other colours.
    if (format != SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM && format != SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM) {
        return std::unexpected("the screen's format shows other colours than the palette's");
    }

    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, format, SDL_GPU_TEXTURETYPE_2D, SDL_GPU_TEXTUREUSAGE_COLOR_TARGET)) {
        return std::unexpected("the GPU cannot draw into the screen's format");
    }

    GPUPipeline pipeline =
        make_pipeline(gpu, shaders::QUAD_VS, shaders::PRESENT_PS, format, clear ? ADD : SDL_GPUColorTargetBlendState{});
    if (!pipeline) {
        return std::unexpected(last_error());
    }

    GPUPipeline cover{nullptr, {.device = gpu}};
    if (clear) {
        cover = make_pipeline(gpu, shaders::QUAD_VS, shaders::PRESENT_PS, format, COVER);
        if (!cover) {
            return std::unexpected(last_error());
        }
    }

    // The full-colour path's pipelines are made on the first resolved draw,
    // so a CPU picture does not need the integer game image's format.
    Presenter made(gpu, std::move(pipeline), std::move(cover), clear);
    made.format_ = format;
    return made;
}

std::expected<void, std::string> Presenter::ensure_resolve() const {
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

    GPUPipeline present_image = make_pipeline(device_, shaders::QUAD_VS, shaders::PRESENT_IMAGE_PS, format_);
    if (!present_image) {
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
    present_image_ = std::move(present_image);
    empty_ = std::move(empty);
    return {};
}

std::expected<void, std::string> Presenter::fit_image(std::int32_t width, std::int32_t height) const {
    if (image_ && image_width_ == width && image_height_ == height) {
        return {};
    }

    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = GAME_IMAGE_FORMAT;
    info.usage = GAME_IMAGE_USAGE;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    GPUTexture made(SDL_CreateGPUTexture(device_, &info), {.device = device_});
    if (!made) {
        return std::unexpected(last_error());
    }

    image_ = std::move(made);
    image_width_ = width;
    image_height_ = height;
    return {};
}

std::expected<void, std::string> Presenter::draw(SDL_GPUCommandBuffer* commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const GPURenderer& renderer,
                                                 const renderer::Palette& palette, const FrameEffects& effects) const {
    if (screen.texture == nullptr || place.right <= place.left || place.bottom <= place.top) {
        return {};
    }

    // Only fall back before recording either pass. A failure during a
    // render pass still belongs to the caller.
    if (!clear_ && !resolve_error_) {
        auto ready = ensure_resolve();
        if (ready) {
            ready = fit_image(renderer.width(), renderer.height());
        }

        if (ready) {
            return draw_resolved(commands, screen, place, renderer, palette, effects);
        }

        resolve_error_ = std::move(ready.error());
        image_.reset();
        resolve_.reset();
        present_image_.reset();
        empty_.reset();
    }

    return draw_planes(commands, screen, place,
                       {.textures = {renderer.indices(), renderer.layers(), renderer.casts()},
                        .width = renderer.width(),
                        .height = renderer.height()},
                       palette, effects.style.drop_shadow);
}

std::expected<void, std::string> Presenter::draw_resolved(SDL_GPUCommandBuffer* commands,
                                                          const wh::sdl::SwapchainTexture& screen,
                                                          const renderer::ClipRect& place, const GPURenderer& renderer,
                                                          const renderer::Palette& palette,
                                                          const FrameEffects& effects) const {
    const renderer::gpu::Style& style = effects.style;
    const EffectInputs& inputs = effects.inputs;
    const std::int32_t width = renderer.width();
    const std::int32_t height = renderer.height();

    ResolveUniforms resolving = resolve_uniforms(width, height, palette, style.drop_shadow);
    if (style.lighting) {
        light_uniforms(resolving, *style.lighting, inputs.lights);
    }

    if (style.particles && !inputs.particles.empty()) {
        constexpr std::uint32_t WHOLE = 256;
        const std::vector<std::uint32_t> words = particle_words(inputs.particles);
        const auto bytes_size = static_cast<std::uint32_t>(words.size() * sizeof(std::uint32_t));
        if (bytes_size > particle_words_size_) {
            SDL_GPUBufferCreateInfo info{};
            info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
            info.size = bytes_size;
            particle_words_.reset(SDL_CreateGPUBuffer(device_, &info));
            particle_words_size_ = particle_words_ ? bytes_size : 0;
            if (!particle_words_) {
                return std::unexpected(last_error());
            }
        }

        if (bytes_size > particle_transfer_size_) {
            SDL_GPUTransferBufferCreateInfo info{};
            info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
            info.size = bytes_size;
            particle_transfer_.reset(SDL_CreateGPUTransferBuffer(device_, &info));
            particle_transfer_size_ = particle_transfer_ ? bytes_size : 0;
            if (!particle_transfer_) {
                return std::unexpected(last_error());
            }
        }

        void* mapped = SDL_MapGPUTransferBuffer(device_, particle_transfer_.get(), true);
        if (mapped == nullptr) {
            return std::unexpected(last_error());
        }

        std::memcpy(mapped, words.data(), bytes_size);
        SDL_UnmapGPUTransferBuffer(device_, particle_transfer_.get());
        SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
        if (copy == nullptr) {
            return std::unexpected(last_error());
        }

        const SDL_GPUTransferBufferLocation from{.transfer_buffer = particle_transfer_.get(), .offset = 0};
        const SDL_GPUBufferRegion to{.buffer = particle_words_.get(), .offset = 0, .size = bytes_size};
        SDL_UploadToGPUBuffer(copy, &from, &to, true);
        SDL_EndGPUCopyPass(copy);
        resolving.particle_count = {static_cast<std::int32_t>(words.size() / 4),
                                    static_cast<std::int32_t>(std::min(style.particles->strength, WHOLE)), 0, 0};
    }

    {
        SDL_GPUColorTargetInfo target{};
        target.texture = image_.get();
        target.load_op = SDL_GPU_LOADOP_DONT_CARE;
        target.store_op = SDL_GPU_STOREOP_STORE;
        target.cycle = true;
        const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
        if (!pass) {
            return std::unexpected(last_error());
        }

        const QuadUniforms quad{.area = {0, 0, width, height}, .target = {width, height, 0, 0}};
        const std::array<SDL_GPUTexture*, 3> planes{renderer.indices(), renderer.layers(), renderer.casts()};
        std::array<SDL_GPUBuffer*, 1> particle_buffers{resolving.particle_count.at(0) == 0 ? empty_.get()
                                                                                           : particle_words_.get()};
        SDL_BindGPUGraphicsPipeline(pass.get(), resolve_.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, planes.data(), static_cast<std::uint32_t>(planes.size()));
        SDL_BindGPUFragmentStorageBuffers(pass.get(), 0, particle_buffers.data(),
                                          static_cast<std::uint32_t>(particle_buffers.size()));
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &resolving, static_cast<std::uint32_t>(sizeof(resolving)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    }

    {
        SDL_GPUColorTargetInfo target{};
        target.texture = screen.texture;
        target.load_op = SDL_GPU_LOADOP_LOAD;
        target.store_op = SDL_GPU_STOREOP_STORE;
        const wh::sdl::RenderPass pass(SDL_BeginGPURenderPass(commands, &target, 1, nullptr));
        if (!pass) {
            return std::unexpected(last_error());
        }

        const QuadUniforms quad{
            .area = {place.left, place.top, place.right, place.bottom},
            .target = {static_cast<std::int32_t>(screen.width), static_cast<std::int32_t>(screen.height), 0, 0}};
        const PresentImageUniforms uniforms = present_image_uniforms(place, width, height);
        SDL_GPUTexture* picture = image_.get();
        SDL_BindGPUGraphicsPipeline(pass.get(), present_image_.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, &picture, 1);
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    }

    return {};
}

std::expected<void, std::string> Presenter::draw(SDL_GPUCommandBuffer* commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const CPUPicture& picture,
                                                 const renderer::Palette& palette) const {
    // Without a shadow the shader reads no layer and no cast, but each of
    // its textures needs one bound.
    SDL_GPUTexture* indices = picture.indices();
    return draw_planes(commands, screen, place,
                       {.textures = {indices, indices, indices}, .width = picture.width(), .height = picture.height()},
                       palette, std::nullopt);
}

std::expected<void, std::string> Presenter::draw_planes(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const Planes& planes,
                                                        const renderer::Palette& palette,
                                                        const std::optional<DropShadow>& shadow) const {
    if (screen.texture == nullptr || place.right <= place.left || place.bottom <= place.top) {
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

    const QuadUniforms quad{
        .area = {place.left, place.top, place.right, place.bottom},
        .target = {static_cast<std::int32_t>(screen.width), static_cast<std::int32_t>(screen.height), 0, 0}};
    const auto draw_through = [&](const GPUPipeline& pipeline, const renderer::Palette& colours,
                                  const std::optional<DropShadow>& shading) {
        const PresentUniforms uniforms = present_uniforms(place, planes.width, planes.height, colours, shading);
        SDL_BindGPUGraphicsPipeline(pass.get(), pipeline.get());
        SDL_BindGPUFragmentStorageTextures(pass.get(), 0, planes.textures.data(),
                                           static_cast<std::uint32_t>(planes.textures.size()));
        SDL_PushGPUVertexUniformData(commands, 0, &quad, static_cast<std::uint32_t>(sizeof(quad)));
        SDL_PushGPUFragmentUniformData(commands, 0, &uniforms, static_cast<std::uint32_t>(sizeof(uniforms)));
        SDL_DrawGPUPrimitives(pass.get(), QUAD_VERTICES, 1, 0, 0);
    };
    if (!clear_) {
        draw_through(pipeline_, palette, shadow);
        return {};
    }

    renderer::Palette cover;
    cover.fill(BLACK);
    cover.at(*clear_) = WHITE;
    // The cover's black and white are a mask: shading it would let part of
    // the screen through.
    draw_through(cover_, cover, std::nullopt);
    renderer::Palette colours = palette;
    colours.at(*clear_) = BLACK;
    draw_through(pipeline_, colours, shadow);
    return {};
}

}  // namespace wh::gpu
