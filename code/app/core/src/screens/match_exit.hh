// SPDX-License-Identifier: GPL-3.0-or-later
// The way out of a match on the SDL renderer, WORMHEAD's own, where WA fades
// the match to black: the menu that takes the match's place, going on as it
// does, closes in like a porthole over the match's last picture, from past
// the screen's corners to its middle (Porthole).
#pragma once

#include <screens/porthole.hh>

#include <wh/gpu/lens.hh>
#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::app {

class MatchExit {
public:
    // For a screen of `size` pixels in `format` (sdl::swapchain_format), on
    // `device`, shown through `lens`, made for that format: both outlive it.
    // Refused where the GPU can't keep the pictures.
    [[nodiscard]] static std::expected<MatchExit, std::string> create(const sdl::GpuDevice& device,
                                                                      SDL_GPUTextureFormat format,
                                                                      const sdl::PixelSize& size,
                                                                      const gpu::Lens& lens);

    // The match's last picture, as a screen the match's passes draw on,
    // once, before the first draw; its smaller copies are made after them,
    // recorded into `commands`.
    [[nodiscard]] sdl::SwapchainTexture match_picture() const { return match_.screen(); }

    void finish_match_picture(SDL_GPUCommandBuffer* commands) const { match_.finish(commands); }

    // The menu's picture, as a screen the menu's passes draw on before each
    // draw; its smaller copies are made after them, recorded into
    // `commands`.
    [[nodiscard]] sdl::SwapchainTexture menu_picture() const { return menu_.picture(); }

    void finish_menu_picture(SDL_GPUCommandBuffer* commands) const { menu_.finish_picture(commands); }

    // The menu closes in from `now_ms` on.
    void start(std::uint64_t now_ms) { menu_.start(now_ms); }

    [[nodiscard]] bool started() const { return menu_.started(); }

    // Whether the menu has closed in all the way at `now_ms`, over the whole
    // of the screen.
    [[nodiscard]] bool closed(std::uint64_t now_ms) const { return menu_.done(now_ms); }

    // The match's last picture over the whole of `screen`, and the menu
    // over it as it closes in at `now_ms`, recorded into `commands`.
    [[nodiscard]] std::expected<void, std::string> draw(SDL_GPUCommandBuffer* commands,
                                                        const sdl::SwapchainTexture& screen,
                                                        std::uint64_t now_ms) const;

private:
    MatchExit(const gpu::Lens& lens, gpu::ScreenPicture&& match, Porthole&& menu)
        : lens_(&lens)
        , match_(std::move(match))
        , menu_(std::move(menu)) {}

    const gpu::Lens* lens_;
    gpu::ScreenPicture match_;
    Porthole menu_;
};

}  // namespace wh::app
