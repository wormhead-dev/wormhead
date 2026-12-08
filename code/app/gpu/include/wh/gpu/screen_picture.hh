// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::ScreenPicture -- a colour picture the screen's passes draw on in
// the screen's place, kept to be shown again through a Lens: what the screen
// showed at a moment, as the menu a match loads from.
#pragma once

#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <string>
#include <utility>

namespace wh::gpu {

class ScreenPicture {
public:
    // A picture `width` by `height` pixels in `format`, the screen's, on
    // `device`, which outlives it. Refused when the GPU can't both draw on
    // the format and read it between pixels.
    [[nodiscard]] static std::expected<ScreenPicture, std::string> create(const wh::sdl::GpuDevice& device,
                                                                          SDL_GPUTextureFormat format,
                                                                          std::int32_t width, std::int32_t height);

    // The picture as a screen, for the passes that draw on one.
    [[nodiscard]] wh::sdl::SwapchainTexture screen() const {
        return {.texture = texture_.get(),
                .width = static_cast<std::uint32_t>(width_),
                .height = static_cast<std::uint32_t>(height_)};
    }

    // The picture's smaller copies made from what was drawn on it, each half
    // the size of the one before, which a lens that blurs reads: recorded
    // into `commands` after the passes that drew on the picture.
    void finish(SDL_GPUCommandBuffer* commands) const;

    [[nodiscard]] SDL_GPUTexture* texture() const { return texture_.get(); }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

private:
    ScreenPicture(wh::sdl::GPUTexture texture, std::int32_t width, std::int32_t height)
        : texture_(std::move(texture))
        , width_(width)
        , height_(height) {}

    wh::sdl::GPUTexture texture_;
    std::int32_t width_;
    std::int32_t height_;
};

}  // namespace wh::gpu
