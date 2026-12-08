// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/match_exit.hh>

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

std::expected<MatchExit, std::string> MatchExit::create(const sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                        const sdl::PixelSize& size, const gpu::Lens& lens) {
    auto match = gpu::ScreenPicture::create(device, format, size.width, size.height);
    if (!match) {
        return std::unexpected(std::move(match.error()));
    }

    auto menu = Porthole::create(device, format, size, lens, Porthole::Way::CLOSES);
    if (!menu) {
        return std::unexpected(std::move(menu.error()));
    }

    return MatchExit(lens, std::move(*match), std::move(*menu));
}

std::expected<void, std::string> MatchExit::draw(SDL_GPUCommandBuffer* commands, const sdl::SwapchainTexture& screen,
                                                 std::uint64_t now_ms) const {
    // The match as it was, through the lens unopened: the whole picture, as
    // it is.
    if (auto drawn = lens_->draw(commands, screen, match_, porthole_shape(0.0F)); !drawn) {
        return drawn;
    }

    return menu_.draw(commands, screen, now_ms);
}

}  // namespace wh::app
