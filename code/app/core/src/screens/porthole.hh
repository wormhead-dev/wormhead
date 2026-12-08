// SPDX-License-Identifier: GPL-3.0-or-later
// A screen's picture going like a porthole on the SDL renderer, WORMHEAD's
// own, the ways into a match and out of it: opening from its middle over the
// screen that takes its place, which goes on beneath it, or closing in over
// the screen it takes the place of, from past the screen's corners to its
// middle. The farther open it is, the more the picture swells and blurs and
// the farther its colours part toward the rim.
#pragma once

#include <wh/gpu/lens.hh>
#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <utility>

namespace wh::app {

// How the picture shows when `part` of the way open, from 0, the picture
// whole, to 1, gone: a part outside that is taken as its end.
[[nodiscard]] gpu::Lens::Shape porthole_shape(float part);

class Porthole {
public:
    // Which way the picture goes: opening until gone, or closing in until
    // whole.
    enum class Way : std::uint8_t {
        OPENS,
        CLOSES
    };

    // How long the picture takes to open or to close.
    static constexpr std::uint64_t TAKES_MS = 600;

    // Going `way`, for a screen of `size` pixels in `format`
    // (sdl::swapchain_format), on `device`, shown through `lens`, made for
    // that format: both outlive it. Refused where the GPU can't keep the
    // picture.
    [[nodiscard]] static std::expected<Porthole, std::string> create(const sdl::GpuDevice& device,
                                                                     SDL_GPUTextureFormat format,
                                                                     const sdl::PixelSize& size, const gpu::Lens& lens,
                                                                     Way way);

    // The picture, as a screen the passes of the screen it shows draw on,
    // before a draw.
    [[nodiscard]] sdl::SwapchainTexture picture() const { return picture_.screen(); }

    // The picture's smaller copies, which the blur reads, made once the
    // screen it shows is drawn on it, recorded into `commands` after its
    // passes.
    void finish_picture(SDL_GPUCommandBuffer* commands) const { picture_.finish(commands); }

    // The picture opens or closes from `now_ms` on.
    void start(std::uint64_t now_ms) { started_ms_ = now_ms; }

    // Whether the picture has begun to open or close (start()).
    [[nodiscard]] bool started() const { return started_ms_.has_value(); }

    // Whether the picture has opened or closed all the way at `now_ms`: gone
    // from the screen, or over the whole of it.
    [[nodiscard]] bool done(std::uint64_t now_ms) const;

    // The picture over the whole of `screen`, at `now_ms`, recorded into
    // `commands`: until start(), whole when it opens and not there when it
    // closes, then opening or closing.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const sdl::SwapchainTexture& screen,
                                                        std::uint64_t now_ms) const;

private:
    Porthole(const gpu::Lens& lens, gpu::ScreenPicture&& picture, Way way)
        : lens_(&lens)
        , picture_(std::move(picture))
        , way_(way) {}

    // How far open the picture is at `now_ms`, 0 to 1.
    [[nodiscard]] float open_part(std::uint64_t now_ms) const;

    const gpu::Lens* lens_;
    gpu::ScreenPicture picture_;
    Way way_;
    // When the picture began to open or close.
    std::optional<std::uint64_t> started_ms_;
};

}  // namespace wh::app
