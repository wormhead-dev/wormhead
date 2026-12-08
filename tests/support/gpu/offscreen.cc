// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/offscreen.hh>

#include <wh/sdl/gpu/gpu_objects.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <expected>
#include <span>
#include <string>
#include <utility>

namespace wh::testing {

namespace {

constexpr std::size_t BYTES_PER_PIXEL = 4;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

}  // namespace

Picture draw_offscreen(const sdl::GpuDevice& device, const sdl::Window& window, std::uint32_t width,
                       std::uint32_t height, const SDL_FColor& under, const Draw& draw) {
    SDL_GPUDevice* gpu = device.get();
    const SDL_GPUTextureFormat format = SDL_GetGPUSwapchainTextureFormat(gpu, window.get());
    const bool bgra = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    REQUIRE((bgra || format == SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM));

    SDL_GPUTextureCreateInfo texture_info{};
    texture_info.type = SDL_GPU_TEXTURETYPE_2D;
    texture_info.format = format;
    texture_info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    texture_info.width = width;
    texture_info.height = height;
    texture_info.layer_count_or_depth = 1;
    texture_info.num_levels = 1;
    const sdl::GPUTexture texture(SDL_CreateGPUTexture(gpu, &texture_info), {.device = gpu});
    REQUIRE(texture != nullptr);

    const std::size_t size = static_cast<std::size_t>(width) * height * BYTES_PER_PIXEL;
    SDL_GPUTransferBufferCreateInfo transfer_info{};
    transfer_info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_DOWNLOAD;
    transfer_info.size = static_cast<std::uint32_t>(size);
    const sdl::GPUTransferBuffer transfer(SDL_CreateGPUTransferBuffer(gpu, &transfer_info), {.device = gpu});
    REQUIRE(transfer != nullptr);

    sdl::CommandBuffer commands = must(sdl::CommandBuffer::acquire(device));
    const sdl::SwapchainTexture frame{.texture = texture.get(), .width = width, .height = height};
    // The pass ends as soon as it has cleared the frame.
    must(sdl::begin_clear_pass(commands, frame, under)).reset();
    draw(commands, frame);

    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands.get());
    REQUIRE(copy != nullptr);

    SDL_GPUTextureRegion from{};
    from.texture = texture.get();
    from.w = width;
    from.h = height;
    from.d = 1;
    SDL_GPUTextureTransferInfo to{};
    to.transfer_buffer = transfer.get();
    to.pixels_per_row = width;
    to.rows_per_layer = height;
    SDL_DownloadFromGPUTexture(copy, &from, &to);
    SDL_EndGPUCopyPass(copy);
    must(commands.submit());
    REQUIRE(SDL_WaitForGPUIdle(gpu));

    const auto* mapped = static_cast<const std::uint8_t*>(SDL_MapGPUTransferBuffer(gpu, transfer.get(), false));
    REQUIRE(mapped != nullptr);

    const std::span<const std::uint8_t> bytes(mapped, size);
    Picture picture{.width = width, .height = height, .pixels = {}};
    picture.pixels.reserve(size / BYTES_PER_PIXEL);
    for (std::size_t start = 0; start < size; start += BYTES_PER_PIXEL) {
        const std::span<const std::uint8_t> pixel = bytes.subspan(start, BYTES_PER_PIXEL);
        picture.pixels.push_back(bgra ? Colour{pixel[2], pixel[1], pixel[0], pixel[3]}
                                      : Colour{pixel[0], pixel[1], pixel[2], pixel[3]});
    }

    SDL_UnmapGPUTransferBuffer(gpu, transfer.get());
    return picture;
}

}  // namespace wh::testing
