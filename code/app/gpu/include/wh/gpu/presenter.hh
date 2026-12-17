// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Presenter -- the GPU renderer's index target, or a CPU
// picture's, shown in colour, as WA.exe's display driver shows its back
// buffer: each pixel of a placed rectangle of the screen takes the palette's
// colour of the index under it, nearest, so the frame may be shown at any
// size. The GPU world picture is first resolved into an integer full-colour
// game image with the drop shadow, the bloom when on is worked out over that
// image, and the finished image is shown; the CPU picture and the HUD's clear
// picture keep the direct palette path.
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

namespace wh::gpu {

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
    // `style`'s drop shadow, its bloom worked out when `style` has one, and
    // the image shown over `place` of the screen, recorded into `commands`;
    // the rest of the screen keeps what it holds. With a `clear` index the
    // target is shown directly through the palette instead, as the HUD's own
    // clear picture needs, which keeps the drop shadow and does not bloom. A
    // screen without a texture (a minimised window's) or a place without
    // pixels draws nothing. A presenter with a clear index leaves the screen's
    // alpha as it is.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette,
                                                        const renderer::gpu::Style& style = {}) const;

    // The same for a picture the CPU drew, as uploaded last. The CPU marks no
    // layers, so the picture has no drop shadow or bloom.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const CPUPicture& picture,
                                                        const renderer::Palette& palette) const;

private:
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

    // The resolve pass, the bloom's passes when `style` asks for it, and the
    // full-colour present pass, for the GPU world picture. `renderer` must be
    // a target without a clear index.
    [[nodiscard]] std::expected<void, std::string> draw_resolved(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const GPURenderer& renderer, const renderer::Palette& palette, const renderer::gpu::Style& style) const;

    // The game images are `width` by `height` pixels, made again when they
    // were another size; an error when they can't be made.
    [[nodiscard]] std::expected<void, std::string> fit_image(std::int32_t width, std::int32_t height) const;

    // The bloom's grid textures are `columns` by `rows` cells, made again
    // when they were another size; an error when they can't be made.
    [[nodiscard]] std::expected<void, std::string> fit_grid(std::int32_t columns, std::int32_t rows) const;

    Presenter(SDL_GPUDevice* device, wh::sdl::GPUPipeline pipeline, wh::sdl::GPUPipeline cover,
              wh::sdl::GPUPipeline resolve, wh::sdl::GPUPipeline present_image, wh::sdl::GPUPipeline bloom_source,
              wh::sdl::GPUPipeline blur, wh::sdl::GPUPipeline bloom, std::optional<std::uint8_t> clear)
        : device_(device)
        , pipeline_(std::move(pipeline))
        , cover_(std::move(cover))
        , resolve_(std::move(resolve))
        , present_image_(std::move(present_image))
        , bloom_source_(std::move(bloom_source))
        , blur_(std::move(blur))
        , bloom_(std::move(bloom))
        , clear_(clear) {}

    SDL_GPUDevice* device_ = nullptr;
    // Draws the palette's colours: over the screen's own, or added to them
    // when there is a clear index.
    wh::sdl::GPUPipeline pipeline_;
    // With a clear index, the pass before: the screen blacked out where the
    // picture is not clear.
    wh::sdl::GPUPipeline cover_;
    // The full-colour path: the index target resolved with the drop shadow,
    // the bloom's bright source and its blur over the grid, the glow added
    // back, then the game image placed on the screen.
    wh::sdl::GPUPipeline resolve_;
    wh::sdl::GPUPipeline present_image_;
    wh::sdl::GPUPipeline bloom_source_;
    wh::sdl::GPUPipeline blur_;
    wh::sdl::GPUPipeline bloom_;
    // The integer game images: R16G16B16A16_UINT, drawn and read as storage
    // textures. `image_` holds the resolved picture and `bloomed_` its
    // bloomed copy.
    mutable wh::sdl::GPUTexture image_;
    mutable wh::sdl::GPUTexture bloomed_;
    mutable std::int32_t image_width_ = 0;
    mutable std::int32_t image_height_ = 0;
    // The bloom's grid: R32G32B32A32_UINT, its bright source and blurred
    // result in `grid_`, the blur's first pass in `grid_other_`.
    mutable wh::sdl::GPUTexture grid_;
    mutable wh::sdl::GPUTexture grid_other_;
    mutable std::int32_t grid_width_ = 0;
    mutable std::int32_t grid_height_ = 0;
    std::optional<std::uint8_t> clear_;
};

}  // namespace wh::gpu
