// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::FrameOps -- one frame's work for the GPU: the textures
// to upload first, the ops in order, then the textures no later op reads.
#pragma once

#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/texture.hh>

#include <vector>

namespace wh::renderer::gpu {

struct FrameOps {
    std::vector<Texture> textures{};
    std::vector<Op> ops{};
    std::vector<TextureId> retired{};
};

}  // namespace wh::renderer::gpu
