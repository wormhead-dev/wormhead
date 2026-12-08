// SPDX-License-Identifier: GPL-3.0-or-later
// The copies of the index target that blits reading what they draw over
// read from. A fragment cannot read the target it draws into, so such a
// blit reads a copy made between two render passes. One copy serves each
// such blit up to the first whose area an op drew into since the copy, so
// a frame breaks its pass once for a run of them, not once for each.
#pragma once

#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::gpu {

struct UnderCopy {
    // The op it is made before.
    std::size_t before = 0;
    // The target's areas it copies: those of the blits that read it.
    std::vector<renderer::ClipRect> areas;
};

// Whether the blit's pixels depend on what the target holds under them.
[[nodiscard]] bool reads_under(const renderer::gpu::Blit& blit);

// The copies, in order, that `ops` drawn on a `width` by `height` target
// read from.
[[nodiscard]] std::vector<UnderCopy> plan_under_copies(const std::vector<renderer::gpu::Op>& ops, std::int32_t width,
                                                       std::int32_t height);

}  // namespace wh::gpu
