// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/window.hh>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_video.h>

#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace wh::sdl {

#ifdef NDEBUG
inline constexpr bool GPU_DEBUG_LAYER = false;
#else
inline constexpr bool GPU_DEBUG_LAYER = true;
#endif

struct DestroyGpuDevice {
    void operator()(SDL_GPUDevice* device) const { SDL_DestroyGPUDevice(device); }
};

struct DestroySwapchain {
    SDL_GPUDevice* device = nullptr;

    void operator()(SDL_Window* window) const { SDL_ReleaseWindowFromGPUDevice(device, window); }
};

using GpuDevice = std::unique_ptr<SDL_GPUDevice, DestroyGpuDevice>;
using Swapchain = std::unique_ptr<SDL_Window, DestroySwapchain>;

// Whether SDL finds a video driver and a GPU device.
[[nodiscard]] bool gpu_available();
// The GPU drivers SDL can make a device on here, by SDL's names for them,
// as "vulkan", "direct3d12" and "metal", in the order SDL picks them in.
[[nodiscard]] std::vector<std::string> gpu_drivers();
// A device on `driver`, by SDL's name for it; on the one SDL picks when it
// is empty.
[[nodiscard]] std::expected<GpuDevice, std::string> create_gpu_device(std::string_view driver = {});
// SDL's name for the driver `device` is on.
[[nodiscard]] std::string gpu_driver(const GpuDevice& device);
[[nodiscard]] std::expected<Swapchain, std::string> create_swapchain(const GpuDevice& device, const Window& window);
// The format of the textures the swapchain hands out to draw a frame on.
[[nodiscard]] SDL_GPUTextureFormat swapchain_format(const Swapchain& swapchain);
// The size in pixels of the swapchain's window.
[[nodiscard]] std::expected<PixelSize, std::string> pixel_size(const Swapchain& swapchain);
// From the next frame, with `vsync` each frame waits for the screen's
// refresh, as a new swapchain's do, and never tears. Without, a frame is
// shown as soon as it is drawn: the newest on the next refresh where the GPU
// can, and else at once, which may tear. A GPU that has neither keeps
// vsync, and says so.
[[nodiscard]] std::expected<void, std::string> set_vsync(const Swapchain& swapchain, bool vsync);

}  // namespace wh::sdl
