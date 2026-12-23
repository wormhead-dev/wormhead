// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/gpu/gpu.hh>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <cstdint>
#include <expected>
#include <functional>
#include <memory>
#include <string>
#include <vector>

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
    // Cancels this buffer if it is dropped unsubmitted without a swapchain
    // texture, submitting and running the submitted callbacks otherwise.
    ~CommandBuffer();

    // For a renderer that records into the buffer itself, as RmlUi's does.
    [[nodiscard]] SDL_GPUCommandBuffer* get() const { return buffer_; }

    // Calls `done` once this buffer is submitted successfully: from `submit`
    // or from the destructor that has to submit one holding a swapchain
    // texture. A cancelled buffer or a failed submission calls none.
    void after_submit(std::function<void()> done) const;

    // Waits for vsync, which paces the caller.
    [[nodiscard]] std::expected<SwapchainTexture, std::string> acquire_swapchain_texture(const Swapchain& swapchain);
    [[nodiscard]] std::expected<void, std::string> submit();

private:
    explicit CommandBuffer(SDL_GPUCommandBuffer* buffer) : buffer_(buffer) {}

    void notify_submitted() const;

    SDL_GPUCommandBuffer* buffer_;
    bool holds_swapchain_texture_ = false;
    mutable std::vector<std::function<void()>> after_submit_;
};

[[nodiscard]] std::expected<RenderPass, std::string> begin_clear_pass(const CommandBuffer& buffer,
                                                                      const SwapchainTexture& texture,
                                                                      const SDL_FColor& colour);

}  // namespace wh::sdl
