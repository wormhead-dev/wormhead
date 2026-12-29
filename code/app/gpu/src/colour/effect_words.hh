// SPDX-License-Identifier: GPL-3.0-or-later
// The storage buffers a frame's effects fill for the shaders, word by word.
#pragma once

#include <wh/sdl/gpu/gpu_objects.hh>

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace wh::gpu {

// What makes the effects' storage buffers: SDL_CreateGPUBuffer.
using BufferMaker = decltype(&SDL_CreateGPUBuffer);

// A storage buffer of words that a frame's effects fill and a fragment
// shader reads: the frame's lights, or its particles. The buffer and the
// transfer buffer it is sent through grow to the most words a frame held.
class EffectWords {
public:
    explicit EffectWords(SDL_GPUDevice* device);

    // The frame's words, for the packer to fill. They are kept between
    // frames, so a frame as long as the last takes no new memory.
    [[nodiscard]] std::vector<std::uint32_t>& words() { return words_; }

    // Sends the words to the buffer in a copy pass of `commands`. Without
    // words nothing is sent and the buffer is as it was.
    [[nodiscard]] std::expected<void, std::string> upload(SDL_GPUCommandBuffer* commands, BufferMaker make);

    // The buffer, null until words were sent.
    [[nodiscard]] SDL_GPUBuffer* buffer() const { return buffer_.get(); }

    // Releases the buffers.
    void reset();

private:
    SDL_GPUDevice* device_ = nullptr;
    wh::sdl::GPUBuffer buffer_;
    std::uint32_t buffer_size_ = 0;
    wh::sdl::GPUTransferBuffer transfer_;
    std::uint32_t transfer_size_ = 0;
    std::vector<std::uint32_t> words_;
};

}  // namespace wh::gpu
