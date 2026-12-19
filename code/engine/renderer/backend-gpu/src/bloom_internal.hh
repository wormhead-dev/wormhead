// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/renderer/gpu/bloom.hh>

#include <cstdint>
#include <vector>

namespace wh::renderer::gpu {

// Take the glow from the unclipped resolve channels in RGBA order and
// write the world pixels back to the matching 8-bit image.
void bloom_overbright(RgbaImage& image, const std::vector<std::uint16_t>& pixels, const LayerPlanes& planes,
                      const Bloom& bloom);

}  // namespace wh::renderer::gpu
