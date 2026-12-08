// SPDX-License-Identifier: GPL-3.0-or-later
// Owners of the SDL_GPU objects made on a device that outlives them: each is
// released on that device when its owner goes.
#pragma once

#include <SDL3/SDL_gpu.h>

#include <memory>

namespace wh::sdl {

template <auto RELEASE>
struct ReleaseOnDevice {
    SDL_GPUDevice* device = nullptr;

    template <typename Object>
    void operator()(Object* object) const {
        RELEASE(device, object);
    }
};

using GPUBuffer = std::unique_ptr<SDL_GPUBuffer, ReleaseOnDevice<SDL_ReleaseGPUBuffer>>;
using GPUPipeline = std::unique_ptr<SDL_GPUGraphicsPipeline, ReleaseOnDevice<SDL_ReleaseGPUGraphicsPipeline>>;
using GPUSampler = std::unique_ptr<SDL_GPUSampler, ReleaseOnDevice<SDL_ReleaseGPUSampler>>;
using GPUShader = std::unique_ptr<SDL_GPUShader, ReleaseOnDevice<SDL_ReleaseGPUShader>>;
using GPUTexture = std::unique_ptr<SDL_GPUTexture, ReleaseOnDevice<SDL_ReleaseGPUTexture>>;
using GPUTransferBuffer = std::unique_ptr<SDL_GPUTransferBuffer, ReleaseOnDevice<SDL_ReleaseGPUTransferBuffer>>;

}  // namespace wh::sdl
