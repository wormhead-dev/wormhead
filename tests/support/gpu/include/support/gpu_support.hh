// SPDX-License-Identifier: GPL-3.0-or-later
// What the GPU tests share: a device on each GPU driver the machine has, a
// texture to draw on in place of a window's, and a texture's pixels read
// back once the GPU has drawn them.
#pragma once

#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/video.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <string>
#include <utility>
#include <vector>

namespace wh::gpu::testing {

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

struct GPU {
    wh::sdl::Video video;
    wh::sdl::GpuDevice device;
};

// A device on the driver SDL picks.
[[nodiscard]] GPU make_gpu();

// The GPU drivers SDL was built with, each taking its own shader format.
[[nodiscard]] std::vector<std::string> drivers();

// A device on `driver`; the test skips when the machine has no GPU it drives.
[[nodiscard]] GPU make_gpu(const std::string& driver);

// A texture of `format`, `width` by `height` pixels, that a pass draws on as
// on a window's.
[[nodiscard]] wh::sdl::GPUTexture target_texture(const GPU& gpu, SDL_GPUTextureFormat format, std::int32_t width,
                                                 std::int32_t height);

// The same, on `device`, as on an app's own.
[[nodiscard]] wh::sdl::GPUTexture target_texture(const wh::sdl::GpuDevice& device, SDL_GPUTextureFormat format,
                                                 std::int32_t width, std::int32_t height);

// Waits until the GPU has done all it was given. A software GPU can't take
// frame after frame of a window's size unwaited.
void wait_for(const GPU& gpu);

// The texture's bytes, row by row, `bytes_per_pixel` to a pixel, once the GPU
// has done all it was given.
[[nodiscard]] std::vector<std::uint8_t> read_back(const GPU& gpu, SDL_GPUTexture* texture, std::int32_t width,
                                                  std::int32_t height, std::int32_t bytes_per_pixel);

// The same, on `device`, as on an app's own.
[[nodiscard]] std::vector<std::uint8_t> read_back(const wh::sdl::GpuDevice& device, SDL_GPUTexture* texture,
                                                  std::int32_t width, std::int32_t height,
                                                  std::int32_t bytes_per_pixel);

}  // namespace wh::gpu::testing
