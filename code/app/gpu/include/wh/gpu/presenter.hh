// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Presenter -- the GPU renderer's index target, or a CPU
// picture's, shown in colour, as WA.exe's display driver shows its back
// buffer: each pixel of a placed rectangle of the screen takes the palette's
// colour of the index under it, nearest, so the frame may be shown at any
// size. The GPU world picture is first resolved into an integer full-colour
// game image with the drop shadow, lighting and particles, and that image is
// shown; the CPU picture and the HUD's clear picture keep the direct palette
// path.
#pragma once

#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

// What a GPU world picture is drawn with: the style's effects and the
// per-frame inputs they read (the lights and particles in the target's
// pixels). The inputs are borrowed and outlive the draw.
struct FrameEffects {
    renderer::gpu::Style style{};
    const renderer::gpu::EffectInputs* inputs = nullptr;
};

class Presenter {
public:
    // The passes on `device`, which outlives it, for screens of `format` (the
    // swapchain's, SDL_GetGPUSwapchainTextureFormat): B8G8R8A8_UNORM or
    // R8G8B8A8_UNORM, those of SDL's SDR swapchains. Other formats are
    // refused. With a `clear` index, the pixels of that index show nothing:
    // the screen keeps what it holds under them, as under a sprite's index 0,
    // so a picture can be shown over another.
    [[nodiscard]] static std::expected<Presenter, std::string> create(const wh::sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format,
                                                                      std::optional<std::uint8_t> clear = std::nullopt);

    // The GPU renderer's target resolved into the full-colour game image with
    // `effects`' drop shadow, lighting and particles, and the image shown over
    // `place` of the screen, recorded into `commands`; the rest of the screen
    // keeps what it holds. With a `clear` index the target is shown directly
    // through the palette instead, as the HUD's own clear picture needs, which
    // keeps the drop shadow and does not run lighting and particles. A screen
    // without a texture (a minimised window's) or a place without pixels
    // draws nothing. A presenter with a clear index leaves the screen's alpha
    // as it is.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette,
                                                        const FrameEffects& effects = {}) const;

    // The same for a picture the CPU drew, as uploaded last. The CPU marks no
    // layers, so the picture has no drop shadow, lighting or particles.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const CPUPicture& picture,
                                                        const renderer::Palette& palette) const;

    // A world picture uses the palette directly if its full-colour pass
    // cannot be prepared. The drop shadow still works on that path.
    [[nodiscard]] const std::optional<std::string>& fallback_reason() const { return resolve_error_; }

private:
    friend struct testing::PresenterAccess;

    // What the palette shader reads, `width` by `height` pixels: the indices,
    // the layer of each and whether a caster drew it.
    struct Planes {
        std::array<SDL_GPUTexture*, 3> textures{};
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    [[nodiscard]] std::expected<void, std::string> draw_planes(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const Planes& planes, const renderer::Palette& palette,
        const std::optional<renderer::gpu::DropShadow>& shadow) const;

    // The resolve pass and the full-colour present pass, for the GPU world
    // picture. `renderer` must be a target without a clear index.
    [[nodiscard]] std::expected<void, std::string> draw_resolved(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const GPURenderer& renderer, const renderer::Palette& palette, const FrameEffects& effects) const;

    // Makes the full-colour path's pipelines the first time a GPU world
    // picture needs them, so a presenter for a CPU picture never asks the
    // GPU for the integer game image's format or pipelines.
    [[nodiscard]] std::expected<void, std::string> ensure_resolve() const;

    // The game image texture is `width` by `height` pixels, made again when
    // it was another size; an error when it can't be made.
    [[nodiscard]] std::expected<void, std::string> fit_image(std::int32_t width, std::int32_t height) const;

    Presenter(SDL_GPUDevice* device, wh::sdl::GPUPipeline pipeline, wh::sdl::GPUPipeline cover,
              std::optional<std::uint8_t> clear)
        : device_(device)
        , pipeline_(std::move(pipeline))
        , cover_(std::move(cover))
        , light_words_(nullptr, {.device = device})
        , light_transfer_(nullptr, {.device = device})
        , particle_words_(nullptr, {.device = device})
        , particle_transfer_(nullptr, {.device = device})
        , clear_(clear) {}

    SDL_GPUDevice* device_ = nullptr;
    // The screen format the full-colour path's present pipeline draws into.
    SDL_GPUTextureFormat format_ = SDL_GPU_TEXTUREFORMAT_INVALID;
    // Draws the palette's colours: over the screen's own, or added to them
    // when there is a clear index.
    wh::sdl::GPUPipeline pipeline_;
    // With a clear index, the pass before: the screen blacked out where the
    // picture is not clear.
    wh::sdl::GPUPipeline cover_;
    // The full-colour path: the index target resolved with the drop shadow,
    // lighting and particles, then the game image placed on the screen. Made
    // on the first resolved draw; a failure keeps this presenter on the
    // palette path.
    mutable wh::sdl::GPUPipeline resolve_;
    mutable wh::sdl::GPUPipeline present_image_;
    mutable std::optional<std::string> resolve_error_;
    // The integer game image: R16G16B16A16_UINT, drawn and read as a storage
    // texture.
    mutable wh::sdl::GPUTexture image_;
    mutable std::int32_t image_width_ = 0;
    mutable std::int32_t image_height_ = 0;
    // The resolve pass's light and particle storage buffers, and an empty
    // buffer bound when one has no records.
    mutable wh::sdl::GPUBuffer empty_;
    mutable wh::sdl::GPUBuffer light_words_;
    mutable std::uint32_t light_words_size_ = 0;
    mutable wh::sdl::GPUTransferBuffer light_transfer_;
    mutable std::uint32_t light_transfer_size_ = 0;
    mutable std::vector<std::uint32_t> light_upload_;
    mutable wh::sdl::GPUBuffer particle_words_;
    mutable std::uint32_t particle_words_size_ = 0;
    mutable wh::sdl::GPUTransferBuffer particle_transfer_;
    mutable std::uint32_t particle_transfer_size_ = 0;
    mutable std::vector<std::uint32_t> particle_upload_;
    std::optional<std::uint8_t> clear_;
};

}  // namespace wh::gpu
