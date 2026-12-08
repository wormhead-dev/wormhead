// SPDX-License-Identifier: GPL-3.0-or-later
// The layer of the picture a match's draw lands in, told by its depth key:
// the draw list draws the largest key first, furthest back.
#pragma once

#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/list/sort_key.hh>

namespace wh::game {

// Behind the landscape's key the sky and the scenery; the landscape's own
// is the land; the water's body and the near water's two keys are the
// water; between the water and the HUD the things in the world, then what
// is drawn in front of the water; the HUD's keys are 0x10 and under.
[[nodiscard]] renderer::gpu::Layer layer_of(renderer::SortKey key);

}  // namespace wh::game
