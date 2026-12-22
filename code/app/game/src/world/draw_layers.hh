// SPDX-License-Identifier: GPL-3.0-or-later
// The layer of the picture a match's draw lands in, told by its depth key:
// the draw list draws the largest key first, furthest back.
#pragma once

#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/list/sort_key.hh>

namespace wh::game {

// Behind the landscape's key the sky and the scenery; the landscape's own
// is the land; the water's body, the waves and the band behind the land are
// water; between the water and the HUD the things in the world, then what
// is drawn in front of the water; the HUD's keys are 0x10 and under. A
// readable draw that would otherwise be an object (a label, a figure, the
// arrow, the word over an explosion) becomes READABLE, so it keeps casting
// the drop shadow and the radiance cascades' sky enclosure dims it with the
// world around it, while staying unlit and clear of particles. A readable
// draw in front of the water or in the HUD (the crosshair, a pointer) keeps
// its non-casting layer.
[[nodiscard]] renderer::gpu::Layer layer_of(renderer::SortKey key, bool readable = false);

}  // namespace wh::game
