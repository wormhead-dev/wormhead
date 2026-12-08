// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::CPUPicture -- a frame the CPU backend drew on an 8-bit
// surface, copied each frame into an R8_UINT index target on the GPU, which
// the presenter shows as it shows the GPU renderer's.
#pragma once

#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <span>
#include <string>

namespace wh::gpu {

class CPUPicture {
public:
    // A `width` by `height` index target on `device`, which outlives it, all
    // 0.
    [[nodiscard]] static std::expected<CPUPicture, std::string> create(const wh::sdl::GpuDevice& device,
                                                                       std::int32_t width, std::int32_t height);

    // The whole of `pixels`, a surface of the picture's size, copied into
    // the target, recorded into `commands`. A surface of another size is
    // refused before anything is recorded.
    [[nodiscard]] std::expected<void, std::string> upload(SDL_GPUCommandBuffer* commands,
                                                          const renderer::IndexedSurface& pixels);

    // The index target, for a pass that reads it.
    [[nodiscard]] SDL_GPUTexture* indices() const { return target_.get(); }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

private:
    CPUPicture(SDL_GPUDevice* device, std::int32_t width, std::int32_t height);

    // The picture's bytes as `stage` writes them, row after row, copied into
    // the target, recorded into `commands`.
    [[nodiscard]] std::expected<void, std::string> copy_in(SDL_GPUCommandBuffer* commands,
                                                           const std::function<void(std::span<std::byte>)>& stage);

    SDL_GPUDevice* device_;
    std::int32_t width_;
    std::int32_t height_;
    wh::sdl::GPUTexture target_;
    wh::sdl::GPUTransferBuffer transfer_;
};

}  // namespace wh::gpu
