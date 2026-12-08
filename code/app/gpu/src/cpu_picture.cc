// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/gpu/cpu_picture.hh>

#include <index_texture.hh>

#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/messages.hh>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <functional>
#include <span>
#include <string>
#include <utility>

namespace wh::gpu {

namespace {

using wh::sdl::last_error;

// Copied into, and read by the pass that turns indices into colours.
constexpr SDL_GPUTextureUsageFlags PICTURE_USAGE = INDEX_READ;

}  // namespace

CPUPicture::CPUPicture(SDL_GPUDevice* device, std::int32_t width, std::int32_t height)
    : device_(device)
    , width_(width)
    , height_(height)
    , target_(nullptr, {.device = device})
    , transfer_(nullptr, {.device = device}) {}

std::expected<CPUPicture, std::string> CPUPicture::create(const wh::sdl::GpuDevice& device, std::int32_t width,
                                                          std::int32_t height) {
    if (width <= 0 || height <= 0) {
        return std::unexpected("a picture needs a width and a height");
    }

    SDL_GPUDevice* gpu = device.get();
    if (!SDL_GPUTextureSupportsFormat(gpu, INDEX_FORMAT, SDL_GPU_TEXTURETYPE_2D, PICTURE_USAGE)) {
        return std::unexpected("the GPU cannot read an R8_UINT texture");
    }

    CPUPicture made(gpu, width, height);
    made.target_ = make_index_texture(gpu, PICTURE_USAGE, width, height);
    if (!made.target_) {
        return std::unexpected(last_error());
    }

    SDL_GPUTransferBufferCreateInfo info{};
    info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    info.size = static_cast<std::uint32_t>(width) * static_cast<std::uint32_t>(height);
    made.transfer_.reset(SDL_CreateGPUTransferBuffer(gpu, &info));
    if (!made.transfer_) {
        return std::unexpected(last_error());
    }

    // A new texture holds whatever its memory held, and a new picture is all
    // 0, as the GPU renderer's target is.
    auto commands = wh::sdl::CommandBuffer::acquire(device);
    if (!commands) {
        return std::unexpected(commands.error());
    }

    if (auto cleared =
            made.copy_in(commands->get(), [](std::span<std::byte> staged) { std::ranges::fill(staged, std::byte{0}); });
        !cleared) {
        return std::unexpected(std::move(cleared.error()));
    }

    if (auto submitted = commands->submit(); !submitted) {
        return std::unexpected(submitted.error());
    }

    return made;
}

std::expected<void, std::string> CPUPicture::upload(SDL_GPUCommandBuffer* commands,
                                                    const renderer::IndexedSurface& pixels) {
    if (pixels.width() != width_ || pixels.height() != height_) {
        return std::unexpected("the surface isn't the picture's size");
    }

    return copy_in(commands, [this, &pixels](std::span<std::byte> staged) {
        const auto row_bytes = static_cast<std::size_t>(width_);
        if (pixels.stride() == width_) {
            std::memcpy(staged.data(), pixels.pixels().data(), staged.size());
            return;
        }

        // The surface's rows are longer than its width.
        for (std::int32_t y = 0; y < height_; ++y) {
            const std::span<const std::uint8_t> row = pixels.pixels().subspan(
                static_cast<std::size_t>(y) * static_cast<std::size_t>(pixels.stride()), row_bytes);
            std::memcpy(staged.subspan(static_cast<std::size_t>(y) * row_bytes, row_bytes).data(), row.data(),
                        row_bytes);
        }
    });
}

std::expected<void, std::string> CPUPicture::copy_in(SDL_GPUCommandBuffer* commands,
                                                     const std::function<void(std::span<std::byte>)>& stage) {
    // An earlier frame's upload may still read it: cycling gives this frame
    // fresh memory.
    void* mapped = SDL_MapGPUTransferBuffer(device_, transfer_.get(), true);
    if (mapped == nullptr) {
        return std::unexpected(last_error());
    }

    stage({static_cast<std::byte*>(mapped), static_cast<std::size_t>(width_) * static_cast<std::size_t>(height_)});
    SDL_UnmapGPUTransferBuffer(device_, transfer_.get());
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    const SDL_GPUTextureTransferInfo from{.transfer_buffer = transfer_.get(),
                                          .offset = 0,
                                          .pixels_per_row = static_cast<std::uint32_t>(width_),
                                          .rows_per_layer = static_cast<std::uint32_t>(height_)};
    SDL_GPUTextureRegion to{};
    to.texture = target_.get();
    to.w = static_cast<std::uint32_t>(width_);
    to.h = static_cast<std::uint32_t>(height_);
    to.d = 1;
    // The presenter's pass of an earlier frame may still read the target:
    // the whole of it is written, so SDL can cycle it behind the same
    // handle, and indices() stays what it was.
    SDL_UploadToGPUTexture(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    return {};
}

}  // namespace wh::gpu
