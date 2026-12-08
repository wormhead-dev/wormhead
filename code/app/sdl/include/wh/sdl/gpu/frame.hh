// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/gpu/gpu.hh>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <cstdint>
#include <expected>
#include <memory>
#include <string>

namespace wh::sdl {

struct EndRenderPass {
    void operator()(SDL_GPURenderPass* pass) const { SDL_EndGPURenderPass(pass); }
};

using RenderPass = std::unique_ptr<SDL_GPURenderPass, EndRenderPass>;

// Null when there is nothing to draw to, as while the window is minimised.
struct SwapchainTexture {
    SDL_GPUTexture* texture = nullptr;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

class CommandBuffer {
public:
    [[nodiscard]] static std::expected<CommandBuffer, std::string> acquire(const GpuDevice& device);

    CommandBuffer(CommandBuffer&& other) noexcept;
    CommandBuffer& operator=(CommandBuffer&&) = delete;
    // SDL forbids cancelling a buffer that holds a swapchain texture, so an
    // unsubmitted one is submitted then, and cancelled otherwise.
    ~CommandBuffer();

    // For a renderer that records into the buffer itself, as RmlUi's does.
    [[nodiscard]] SDL_GPUCommandBuffer* get() const { return buffer_; }

    // Waits for vsync, which paces the caller.
    [[nodiscard]] std::expected<SwapchainTexture, std::string> acquire_swapchain_texture(const Swapchain& swapchain);
    [[nodiscard]] std::expected<void, std::string> submit();

private:
    explicit CommandBuffer(SDL_GPUCommandBuffer* buffer) : buffer_(buffer) {}

    SDL_GPUCommandBuffer* buffer_;
    bool holds_swapchain_texture_ = false;
};

[[nodiscard]] std::expected<RenderPass, std::string> begin_clear_pass(const CommandBuffer& buffer,
                                                                      const SwapchainTexture& texture,
                                                                      const SDL_FColor& colour);

}  // namespace wh::sdl
