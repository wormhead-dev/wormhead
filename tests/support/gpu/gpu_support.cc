// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/gpu_support.hh>

#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_hints.h>

#include <cstddef>
#include <span>

namespace wh::gpu::testing {

using wh::sdl::CommandBuffer;
using wh::sdl::create_gpu_device;
using wh::sdl::GpuDevice;
using wh::sdl::GPUTransferBuffer;
using wh::sdl::Video;

GPU make_gpu() {
    Video video;
    GpuDevice device = must(create_gpu_device());
    return {.video = std::move(video), .device = std::move(device)};
}

std::vector<std::string> drivers() {
    const int count = SDL_GetNumGPUDrivers();
    std::vector<std::string> names;
    names.reserve(static_cast<std::size_t>(count));
    for (int index = 0; index < count; ++index) {
        names.emplace_back(SDL_GetGPUDriver(index));
    }

    return names;
}

GPU make_gpu(const std::string& driver) {
    Video video;
    SDL_SetHint(SDL_HINT_GPU_DRIVER, driver.c_str());
    std::expected<GpuDevice, std::string> device = create_gpu_device();
    SDL_ResetHint(SDL_HINT_GPU_DRIVER);
    if (!device) {
        SKIP(driver << " makes no device here: " << device.error());
    }

    return {.video = std::move(video), .device = std::move(device).value()};
}

wh::sdl::GPUTexture target_texture(const GPU& gpu, SDL_GPUTextureFormat format, std::int32_t width,
                                   std::int32_t height) {
    return target_texture(gpu.device, format, width, height);
}

wh::sdl::GPUTexture target_texture(const wh::sdl::GpuDevice& device, SDL_GPUTextureFormat format, std::int32_t width,
                                   std::int32_t height) {
    SDL_GPUTextureCreateInfo info{};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = format;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width = static_cast<std::uint32_t>(width);
    info.height = static_cast<std::uint32_t>(height);
    info.layer_count_or_depth = 1;
    info.num_levels = 1;
    wh::sdl::GPUTexture target(SDL_CreateGPUTexture(device.get(), &info), {.device = device.get()});
    REQUIRE(target != nullptr);
    return target;
}

void wait_for(const GPU& gpu) { REQUIRE(SDL_WaitForGPUIdle(gpu.device.get())); }

std::vector<std::uint8_t> read_back(const GPU& gpu, SDL_GPUTexture* texture, std::int32_t width, std::int32_t height,
                                    std::int32_t bytes_per_pixel) {
    return read_back(gpu.device, texture, width, height, bytes_per_pixel);
}

std::vector<std::uint8_t> read_back(const GpuDevice& on, SDL_GPUTexture* texture, std::int32_t width,
                                    std::int32_t height, std::int32_t bytes_per_pixel) {
    SDL_GPUDevice* device = on.get();
    const std::size_t size =
        static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * static_cast<std::size_t>(bytes_per_pixel);
    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    info.size = static_cast<std::uint32_t>(size);
    const GPUTransferBuffer transfer(SDL_CreateGPUTransferBuffer(device, &info), {.device = device});
    REQUIRE(transfer != nullptr);

    CommandBuffer commands = must(CommandBuffer::acquire(on));
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands.get());
    REQUIRE(copy != nullptr);

    SDL_GPUTextureRegion from{};
    from.texture = texture;
    from.w = static_cast<std::uint32_t>(width);
    from.h = static_cast<std::uint32_t>(height);
    from.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = transfer.get();
    to.pixels_per_row = from.w;
    to.rows_per_layer = from.h;
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    must(commands.submit());
    REQUIRE(SDL_WaitForGPUIdle(device));

    const auto* mapped = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(device, transfer.get(), false));
    REQUIRE(mapped != nullptr);

    const std::span<const std::uint8_t> bytes(mapped, size);
    std::vector<std::uint8_t> drawn(bytes.begin(), bytes.end());
    SDL_UnmapGPUTransferBuffer(device, transfer.get());
    return drawn;
}

}  // namespace wh::gpu::testing
