// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Presenter -- the GPU renderer's index target, or a CPU
// picture's, shown in colour, as WA.exe's display driver shows its back
// buffer: each pixel of a placed rectangle of the screen takes the palette's
// colour of the index under it, nearest, so the frame may be shown at any
// size, with the GPU renderer's drop shadow if asked.
#pragma once

#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/renderer/gpu/layers.hh>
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
    // The pass on `device`, which outlives it, for screens of `format` (the
    // swapchain's, SDL_GetGPUSwapchainTextureFormat): B8G8R8A8_UNORM or
    // R8G8B8A8_UNORM, those of SDL's SDR swapchains. Other formats are
    // refused. With a `clear` index, the pixels of that index show nothing:
    // the screen keeps what it holds under them, as under a sprite's index 0,
    // so a picture can be shown over another.
    [[nodiscard]] static std::expected<Presenter, std::string> create(const wh::sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format,
                                                                      std::optional<std::uint8_t> clear = std::nullopt);

    // The renderer's target shown through `palette` over `place` of the
    // screen, recorded into `commands`; the rest of the screen keeps what it
    // holds. A screen without a texture (a minimised window's) or a place
    // without pixels draws nothing. A presenter with a clear index leaves
    // the screen's alpha as it is. With a `shadow`, the background pixels
    // the frame's casters shade keep its part of their colour.
    [[nodiscard]] std::expected<void, std::string> draw(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const GPURenderer& renderer, const renderer::Palette& palette,
        const std::optional<wh::renderer::gpu::DropShadow>& shadow = std::nullopt) const;

    // The same for a picture the CPU drew, as uploaded last. The CPU marks no
    // layers, so the picture has no drop shadow.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const CPUPicture& picture,
                                                        const renderer::Palette& palette) const;

private:
    // What the shader reads, `width` by `height` pixels: the indices, the
    // layer of each and whether a caster drew it.
    struct Planes {
        std::array<SDL_GPUTexture*, 3> textures{};
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    [[nodiscard]] std::expected<void, std::string> draw_planes(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const Planes& planes, const renderer::Palette& palette,
        const std::optional<wh::renderer::gpu::DropShadow>& shadow) const;

    Presenter(wh::sdl::GPUPipeline pipeline, wh::sdl::GPUPipeline cover, std::optional<std::uint8_t> clear)
        : pipeline_(std::move(pipeline))
        , cover_(std::move(cover))
        , clear_(clear) {}

    // Draws the palette's colours: over the screen's own, or added to them
    // when there is a clear index.
    wh::sdl::GPUPipeline pipeline_;
    // With a clear index, the pass before: the screen blacked out where the
    // picture is not clear.
    wh::sdl::GPUPipeline cover_;
    std::optional<std::uint8_t> clear_;
};

}  // namespace wh::gpu
