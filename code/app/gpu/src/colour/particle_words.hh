// SPDX-License-Identifier: GPL-3.0-or-later
// A frame's particles as the resolve shaders read them.
#pragma once

#include <wh/renderer/gpu/effects.hh>

#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::gpu {

// The packed particles of a frame.
struct ParticleWords {
    std::size_t count = 0;
    std::uint32_t records_offset = 0;  // bytes
};

// The particle storage buffer in `words`, for a `width` by `height` picture:
// a tile grid of 16-by-16 pixel tiles, each tile's header giving its first
// entry and count in a flat list of particle records, then the records
// themselves. Held to the specification's limits, one 16-byte record each.
// The shader reads only the tile of the pixel it resolves, and never loops
// over particles that cannot cover it. Without particles or pixels `words` is
// left empty.
[[nodiscard]] ParticleWords pack_particles(std::span<const renderer::gpu::Particle> particles, std::int32_t width,
                                           std::int32_t height, std::vector<std::uint32_t>& words);

}  // namespace wh::gpu
