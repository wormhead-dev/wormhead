// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/world/draw_backend.hh>
#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>

namespace wh::app {

namespace test {
struct AppAccess;
}  // namespace test

// The layer each of a frame's ops draws, the effects it is drawn with, and
// the lights and particles they read. The inputs are borrowed and outlive
// the draw.
struct WorldEffects {
    std::span<const renderer::gpu::LayerMark> layers;
    std::optional<renderer::gpu::DropShadow> shadow;
    std::optional<renderer::gpu::Lighting> lighting;
    std::optional<renderer::gpu::Particles> particles;
    std::optional<renderer::gpu::Bloom> bloom;
    const renderer::gpu::EffectInputs* inputs = nullptr;
    bool global_illumination = false;
};

// The picture a screen's world is drawn into, a match, the menu's sky or its
// stage, and its showing over the screen in colour: by the GPU from the SDL
// backend's ops, with the effects the shadow asks for, or copied from the CPU
// backend's pixels.
class WorldPicture {
public:
    // A picture `size` pixels on `device` for `backend`'s frames, shown on
    // screens of `format` (sdl::swapchain_format). With a `clear` index, its
    // pixels of that index show what the screen holds under them.
    [[nodiscard]] static std::expected<WorldPicture, std::string> create(
        const sdl::GpuDevice& device, SDL_GPUTextureFormat format, const sdl::PixelSize& size,
        game::DrawBackend backend, std::optional<std::uint8_t> clear = std::nullopt);

    // The picture is `size` pixels from now on, made again on `device` when
    // it is another size: whether it was, so the world draws its frames for
    // a picture that holds none of its textures. A size no picture can be
    // made for leaves it at the size it had, with a warning naming `world`,
    // once for that size.
    [[nodiscard]] bool fit(const sdl::GpuDevice& device, const sdl::PixelSize& size, std::string_view world);

    // The picture is `size` pixels from now on. The GPU's target is resized
    // in place on `device`, so it keeps the textures it holds and the
    // world's frames need not send them again; the CPU's frames bring all
    // their pixels, so its target is made again. A size no target can be
    // made at leaves it at the size it had, with a warning naming `world`,
    // once for that size.
    void resize(const sdl::GpuDevice& device, const sdl::PixelSize& size, std::string_view world);

    // The picture takes `backend`'s frames from now on, made again on
    // `device` when it took the other's: whether it takes them, so the world
    // switches too, and says so in a debug line naming `world`. One that
    // can't be made leaves the picture as it was, with a warning naming it.
    [[nodiscard]] bool use(const sdl::GpuDevice& device, game::DrawBackend backend, std::string_view world);

    // `pictures`, which show one world, take `backend`'s frames from now on,
    // as `use` does, all of them or none: whether they take them. One that
    // can't be made leaves them all as they were, with a warning naming
    // `world`.
    [[nodiscard]] static bool use_all(const sdl::GpuDevice& device, game::DrawBackend backend,
                                      std::initializer_list<WorldPicture*> pictures, std::string_view world);

    // Whose frames the picture takes.
    [[nodiscard]] game::DrawBackend backend() const;

    // The frame `drawn` into the picture, or copied into it, and the picture
    // shown through `palette` over `place` of `screen`, with `effects` when
    // the GPU drew it, all recorded into `commands`. A frame of the other
    // backend's is refused. After a draw that fails the picture holds no
    // texture: the world's next frame must send each again.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen,
                                                        const renderer::ClipRect& place, const game::WorldPixels& drawn,
                                                        const renderer::Palette& palette,
                                                        const WorldEffects& effects = {});

    [[nodiscard]] std::int32_t width() const;

    [[nodiscard]] std::int32_t height() const;

    [[nodiscard]] std::optional<std::string> fallback_reason() const {
        return backend() == game::DrawBackend::SDL ? presenter_.fallback_reason() : std::nullopt;
    }

    // Why global illumination fell back to the ordinary lighting, when it
    // did; none while the cascades run or run not at all.
    [[nodiscard]] std::optional<std::string> global_illumination_fallback_reason() const {
        return backend() == game::DrawBackend::SDL ? presenter_.global_illumination_fallback_reason() : std::nullopt;
    }

private:
    // The tests' way to force the cascade fallback.
    friend struct test::AppAccess;

    // What a frame is drawn into: the GPU's target, or the CPU's copied.
    using Target = std::variant<gpu::GPURenderer, gpu::CPUPicture>;

    WorldPicture(Target&& target, gpu::Presenter&& presenter);

    // The target `size` pixels: the GPU's resized in place, or the CPU's
    // made again at that size.
    [[nodiscard]] std::expected<void, std::string> resized_target(const sdl::GpuDevice& device,
                                                                  const sdl::PixelSize& size);

    // A target `size` pixels on `device` for `backend`'s frames.
    [[nodiscard]] static std::expected<Target, std::string> make_target(const sdl::GpuDevice& device,
                                                                        game::DrawBackend backend,
                                                                        const sdl::PixelSize& size);

    Target target_;
    gpu::Presenter presenter_;
    // The size no picture could be made for, tried once.
    std::optional<sdl::PixelSize> refused_;
    // Whether the log has said that global illumination fell back.
    bool warned_global_illumination_ = false;
};

}  // namespace wh::app
