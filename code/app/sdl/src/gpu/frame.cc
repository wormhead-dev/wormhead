// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sdl/gpu/frame.hh>

#include <wh/sdl/messages.hh>

#include <utility>

namespace wh::sdl {

std::expected<CommandBuffer, std::string> CommandBuffer::acquire(const GpuDevice& device) {
    SDL_GPUCommandBuffer* buffer = SDL_AcquireGPUCommandBuffer(device.get());
    if (buffer == nullptr) {
        return std::unexpected(last_error());
    }

    return CommandBuffer(buffer);
}

CommandBuffer::CommandBuffer(CommandBuffer&& other) noexcept
    : buffer_(std::exchange(other.buffer_, nullptr))
    , holds_swapchain_texture_(other.holds_swapchain_texture_) {}

CommandBuffer::~CommandBuffer() {
    if (buffer_ == nullptr) {
        return;
    }

    if (holds_swapchain_texture_) {
        SDL_SubmitGPUCommandBuffer(buffer_);
    } else {
        SDL_CancelGPUCommandBuffer(buffer_);
    }
}

std::expected<SwapchainTexture, std::string> CommandBuffer::acquire_swapchain_texture(const Swapchain& swapchain) {
    SwapchainTexture texture;
    if (!SDL_WaitAndAcquireGPUSwapchainTexture(buffer_, swapchain.get(), &texture.texture, &texture.width,
                                               &texture.height)) {
        return std::unexpected(last_error());
    }

    if (texture.texture != nullptr) {
        holds_swapchain_texture_ = true;
    }

    return texture;
}

std::expected<void, std::string> CommandBuffer::submit() {
    if (!SDL_SubmitGPUCommandBuffer(std::exchange(buffer_, nullptr))) {
        return std::unexpected(last_error());
    }

    return {};
}

std::expected<RenderPass, std::string> begin_clear_pass(const CommandBuffer& buffer, const SwapchainTexture& texture,
                                                        const SDL_FColor& colour) {
    SDL_GPUColorTargetInfo target{};
    target.texture = texture.texture;
    target.clear_color = colour;
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    RenderPass pass(SDL_BeginGPURenderPass(buffer.get(), &target, 1, nullptr));
    if (!pass) {
        return std::unexpected(last_error());
    }

    return pass;
}

}  // namespace wh::sdl
