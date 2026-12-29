// SPDX-License-Identifier: GPL-3.0-or-later
#include <colour/effect_words.hh>

#include <wh/sdl/messages.hh>

#include <cstring>

namespace wh::gpu {

using wh::sdl::last_error;

EffectWords::EffectWords(SDL_GPUDevice* device)
    : device_(device)
    , buffer_(nullptr, {.device = device})
    , transfer_(nullptr, {.device = device}) {}

std::expected<void, std::string> EffectWords::upload(SDL_GPUCommandBuffer* commands, BufferMaker make) {
    if (words_.empty()) {
        return {};
    }

    const auto bytes_size = static_cast<std::uint32_t>(words_.size() * sizeof(std::uint32_t));
    if (bytes_size > buffer_size_) {
        SDL_GPUBufferCreateInfo info{};
        info.usage = SDL_GPU_BUFFERUSAGE_GRAPHICS_STORAGE_READ;
        info.size = bytes_size;
        buffer_.reset(make(device_, &info));
        buffer_size_ = buffer_ ? bytes_size : 0;
        if (!buffer_) {
            return std::unexpected(last_error());
        }
    }

    if (bytes_size > transfer_size_) {
        SDL_GPUTransferBufferCreateInfo info{};
        info.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
        info.size = bytes_size;
        transfer_.reset(SDL_CreateGPUTransferBuffer(device_, &info));
        transfer_size_ = transfer_ ? bytes_size : 0;
        if (!transfer_) {
            return std::unexpected(last_error());
        }
    }

    void* mapped = SDL_MapGPUTransferBuffer(device_, transfer_.get(), true);
    if (mapped == nullptr) {
        return std::unexpected(last_error());
    }

    std::memcpy(mapped, words_.data(), bytes_size);
    SDL_UnmapGPUTransferBuffer(device_, transfer_.get());
    SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
    if (copy == nullptr) {
        return std::unexpected(last_error());
    }

    const SDL_GPUTransferBufferLocation from{.transfer_buffer = transfer_.get(), .offset = 0};
    const SDL_GPUBufferRegion to{.buffer = buffer_.get(), .offset = 0, .size = bytes_size};
    SDL_UploadToGPUBuffer(copy, &from, &to, true);
    SDL_EndGPUCopyPass(copy);
    return {};
}

void EffectWords::reset() {
    buffer_.reset();
    buffer_size_ = 0;
    transfer_.reset();
    transfer_size_ = 0;
}

}  // namespace wh::gpu
