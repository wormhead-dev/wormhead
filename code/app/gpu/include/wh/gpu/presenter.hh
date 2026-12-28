// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::Presenter -- the GPU renderer's index target, or a CPU
// picture's, shown in colour, as WA.exe's display driver shows its back
// buffer: each pixel of a placed rectangle of the screen takes the palette's
// colour of the index under it, nearest, so the frame may be shown at any
// size. The GPU world picture is first resolved into an integer full-colour
// game image with the drop shadow, lighting and particles. Bloom runs over
// that image before it is shown. The CPU picture and the HUD's clear picture
// keep the direct palette path.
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
#include <memory>
#include <optional>
#include <string>

namespace wh::gpu {

namespace testing {
struct PresenterAccess;
}  // namespace testing

class ColourPicture;

// What a GPU world picture is drawn with: the style's effects and the
// per-frame inputs they read (the lights and particles in the target's
// pixels). The inputs are borrowed and outlive the draw.
struct FrameEffects {
    renderer::gpu::Style style{};
    const renderer::gpu::EffectInputs* inputs = nullptr;
    // The radiance cascades replace the style's lighting when on. Their
    // ambient light comes from `style.lighting` when it is present and from
    // `global_lighting` otherwise; their background base share is at least
    // 192/256, rising to 320/256 for exposed backdrop, and their channel
    // ceiling is fixed at 768, regardless of the selected lighting's `most`.
    // Their sky light reads the map-anchored
    // terrain mask in `inputs->sky`: terrain and objects dim toward the
    // ambient floor in enclosures while the background takes a weaker dim
    // that eases in from open sky; in-world readable marks take the same
    // enclosure dim without lighting or particles; water, front layers and
    // the HUD keep the full ambient. If their resources cannot be prepared,
    // the full-colour path falls back to the ordinary lighting.
    bool global_illumination = false;
    renderer::gpu::Lighting global_lighting{};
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

    Presenter(Presenter&& other) noexcept;
    Presenter& operator=(Presenter&& other) noexcept;
    ~Presenter();

    // The GPU renderer's target resolved into the full-colour game image with
    // `effects`' drop shadow, lighting, particles and bloom, and the image shown over
    // `place` of the screen, recorded into `commands`; the rest of the screen
    // keeps what it holds. With a `clear` index the target is shown directly
    // through the palette instead, as the HUD's own clear picture needs, which
    // keeps the drop shadow. A screen
    // without a texture (a minimised window's) or a place without pixels
    // draws nothing. A presenter with a clear index leaves the screen's alpha
    // as it is. The presenter commits its cached sky terrain once `commands`
    // is submitted successfully; a cancelled buffer leaves the upload to be
    // sent again. The draw makes and keeps what the full-colour picture
    // needs, and gives the picture up for good when the GPU cannot make it.
    [[nodiscard]] std::expected<void, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const GPURenderer& renderer,
                                                        const renderer::Palette& palette,
                                                        const FrameEffects& effects = {});

    // The same for a picture the CPU drew, as uploaded last. The CPU marks no
    // layers, so the picture has no effects.
    [[nodiscard]] std::expected<void, std::string> draw(const wh::sdl::CommandBuffer& commands,
                                                        const wh::sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const CPUPicture& picture,
                                                        const renderer::Palette& palette) const;

    // A world picture uses the palette directly if its full-colour pass
    // cannot be prepared. The drop shadow still works on that path.
    [[nodiscard]] const std::optional<std::string>& fallback_reason() const;

    // Global illumination falls back to the full-colour picture's lighting
    // when its radiance cascades cannot be prepared; this says why, once.
    [[nodiscard]] const std::optional<std::string>& global_illumination_fallback_reason() const;

private:
    friend struct testing::PresenterAccess;

    // What the palette shader reads, `width` by `height` pixels: the indices,
    // the layer of each and whether a caster drew it.
    struct Planes {
        std::array<SDL_GPUTexture*, 3> textures{};
        std::int32_t width = 0;
        std::int32_t height = 0;
    };

    Presenter(SDL_GPUDevice* device, SDL_GPUTextureFormat format, wh::sdl::GPUPipeline pipeline,
              wh::sdl::GPUPipeline cover, std::optional<std::uint8_t> clear);

    [[nodiscard]] std::expected<void, std::string> draw_planes(
        SDL_GPUCommandBuffer* commands, const wh::sdl::SwapchainTexture& screen, const renderer::ClipRect& place,
        const Planes& planes, const renderer::Palette& palette,
        const std::optional<renderer::gpu::DropShadow>& shadow) const;

    // Draws the palette's colours: over the screen's own, or added to them
    // when there is a clear index.
    wh::sdl::GPUPipeline pipeline_;
    // With a clear index, the pass before: the screen blacked out where the
    // picture is not clear.
    wh::sdl::GPUPipeline cover_;
    std::optional<std::uint8_t> clear_;
    // The full-colour path of a GPU world picture without a clear index. It
    // asks the GPU for nothing until such a picture is drawn, so a presenter
    // for a CPU picture never needs the integer game image's format.
    std::unique_ptr<ColourPicture> colour_;
};

}  // namespace wh::gpu
