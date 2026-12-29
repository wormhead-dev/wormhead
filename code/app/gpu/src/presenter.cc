// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/presenter.hh>

#include <colour/colour_picture.hh>
#include <palette_rows.hh>
#include <pipelines.hh>
#include <shader_code.hh>

#include <wh/assets/pictures/rgb.hh>
#include <wh/sdl/messages.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <string>
#include <utility>

namespace wh::gpu {

namespace {

using renderer::gpu::DropShadow;
using wh::sdl::GPUPipeline;
using wh::sdl::last_error;

// present.hlsl's uniform block, as std140 and HLSL both lay it out: rows of
// four words.
struct PresentUniforms {
    std::array<std::int32_t, 4> shown{};
    std::array<std::int32_t, 4> image{};
    std::array<std::int32_t, 4> shadow{};
    PaletteRows palette{};
};

// The layer values present.hlsl reads.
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

// Whether nothing of the screen would be drawn: a screen without a texture
// or a place without pixels.
bool shows_nothing(const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place) {
    return screen.texture == nullptr || place.right <= place.left || place.bottom <= place.top;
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

    return Presenter(gpu, format, std::move(pipeline), std::move(cover), clear);
}

Presenter::Presenter(SDL_GPUDevice* device, SDL_GPUTextureFormat format, GPUPipeline pipeline, GPUPipeline cover,
                     std::optional<std::uint8_t> clear)
    : pipeline_(std::move(pipeline))
    , cover_(std::move(cover))
    , clear_(clear)
    , colour_(std::make_unique<ColourPicture>(device, format)) {}

Presenter::Presenter(Presenter&& other) noexcept = default;
Presenter& Presenter::operator=(Presenter&& other) noexcept = default;
Presenter::~Presenter() = default;

const std::optional<std::string>& Presenter::fallback_reason() const { return colour_->fallback_reason(); }

const std::optional<std::string>& Presenter::global_illumination_fallback_reason() const {
    return colour_->global_illumination_fallback_reason();
}

std::expected<void, std::string> Presenter::draw(const wh::sdl::CommandBuffer& commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const GPURenderer& renderer,
                                                 const renderer::Palette& palette, const FrameEffects& effects) {
    if (shows_nothing(screen, place)) {
        return {};
    }

    if (!clear_ && !colour_->fallback_reason()) {
        auto drawn = colour_->draw(commands, screen, place, renderer, palette, effects);
        if (!drawn) {
            return std::unexpected(std::move(drawn.error()));
        }

        if (*drawn) {
            return {};
        }
    }

    return draw_planes(commands.get(), screen, place,
                       {.textures = {renderer.indices(), renderer.layers(), renderer.casts()},
                        .width = renderer.width(),
                        .height = renderer.height()},
                       palette, effects.style.drop_shadow);
}

std::expected<void, std::string> Presenter::draw(const wh::sdl::CommandBuffer& commands,
                                                 const wh::sdl::SwapchainTexture& screen,
                                                 const renderer::ClipRect& place, const CPUPicture& picture,
                                                 const renderer::Palette& palette) const {
    // Without a shadow the shader reads no layer and no cast, but each of
    // its textures needs one bound.
    SDL_GPUTexture* indices = picture.indices();
    return draw_planes(commands.get(), screen, place,
                       {.textures = {indices, indices, indices}, .width = picture.width(), .height = picture.height()},
                       palette, std::nullopt);
}

std::expected<void, std::string> Presenter::draw_planes(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const Planes& planes,
                                                        const renderer::Palette& palette,
                                                        const std::optional<DropShadow>& shadow) const {
    if (shows_nothing(screen, place)) {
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
        // The placed rectangle, the target's size, the shadow if there is
        // one, and the palette.
        const PresentUniforms uniforms{
            .shown = {place.left, place.top, place.right - place.left, place.bottom - place.top},
            .image = {planes.width, planes.height, 0, 0},
            .shadow = shadow_row(shading),
            .palette = palette_rows(colours),
        };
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
