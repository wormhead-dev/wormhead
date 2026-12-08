// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/porthole.hh>

#include <wh/gpu/lens.hh>
#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::app {

namespace {

// The porthole's opening, WORMHEAD's own. The picture swells and blurs
// faster and faster: the whole of it to 1.45 times its size and its middle
// to 7.25 times (1.45 / (1 - 0.8)), its blur to 10 pixels of a 1080-pixel
// screen, and its red and blue 3.5% apart from its green.
constexpr float SWELL_POWER = 1.5F;
constexpr float MOST_ZOOM = 0.45F;
constexpr float MOST_BULGE = 0.8F;
constexpr float MOST_BLUR = 10.0F / 1080.0F;
constexpr float MOST_SPLIT = 0.035F;
// The opening grows from the middle, easing in and out, to past the
// screen's corners, with a soft rim near half the way to a corner wide.
constexpr float FARTHEST_OPENING = 1.5F;
constexpr float RIM = 0.45F;
// What shows of the picture outside the opening fades, slowly at first.
constexpr float FADE_POWER = 3.0F;

constexpr float THREE = 3.0F;
constexpr float TWO = 2.0F;

// 0 to 1 eased in and out.
float smooth(float part) { return part * part * (THREE - (TWO * part)); }

}  // namespace

gpu::Lens::Shape porthole_shape(float part) {
    const float through = std::clamp(part, 0.0F, 1.0F);
    const float swell = std::pow(through, SWELL_POWER);
    return {.zoom = 1.0F + (MOST_ZOOM * swell),
            .bulge = MOST_BULGE * swell,
            .blur = MOST_BLUR * swell,
            .split = MOST_SPLIT * swell,
            .opening = FARTHEST_OPENING * smooth(through),
            .rim = RIM,
            .shown = 1.0F - std::pow(through, FADE_POWER)};
}

std::expected<Porthole, std::string> Porthole::create(const sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                      const sdl::PixelSize& size, const gpu::Lens& lens, Way way) {
    auto picture = gpu::ScreenPicture::create(device, format, size.width, size.height);
    if (!picture) {
        return std::unexpected(std::move(picture.error()));
    }

    return Porthole(lens, std::move(*picture), way);
}

float Porthole::open_part(std::uint64_t now_ms) const {
    const std::uint64_t gone = !started_ms_ || now_ms <= *started_ms_ ? 0 : std::min(now_ms - *started_ms_, TAKES_MS);
    const float part = static_cast<float>(gone) / static_cast<float>(TAKES_MS);
    return way_ == Way::OPENS ? part : 1.0F - part;
}

bool Porthole::done(std::uint64_t now_ms) const { return started_ms_ && now_ms - *started_ms_ >= TAKES_MS; }

std::expected<void, std::string> Porthole::draw(SDL_GPUCommandBuffer* commands, const sdl::SwapchainTexture& screen,
                                                std::uint64_t now_ms) const {
    return lens_->draw(commands, screen, picture_, porthole_shape(open_part(now_ms)));
}

}  // namespace wh::app
