// SPDX-License-Identifier: GPL-3.0-or-later
// wh::gpu::FrameEffects -- what a presenter draws a GPU world picture with.
#pragma once

#include <wh/renderer/gpu/effects.hh>

namespace wh::gpu {

// What a GPU world picture is drawn with: the style's effects and the
// per-frame inputs they read (the lights and particles in the target's
// pixels). The inputs are borrowed and outlive the draw.
struct FrameEffects {
    renderer::gpu::Style style{};
    const renderer::gpu::EffectInputs* inputs = nullptr;
    // The radiance cascades replace the style's lighting when on. Their
    // ambient light comes from `style.lighting` when it is present and from
    // `global_lighting` otherwise; their background base share is at least
    // 192/256, rising to 320/256 for exposed backdrop, and their channel
    // ceiling is fixed at 768, regardless of the selected lighting's `most`.
    // Their sky light reads the map-anchored
    // terrain mask in `inputs->sky`: terrain and objects dim toward the
    // ambient floor in enclosures while the background takes a weaker dim
    // that eases in from open sky; in-world readable marks take the same
    // enclosure dim without lighting or particles; water, front layers and
    // the HUD keep the full ambient. If their resources cannot be prepared,
    // the full-colour path falls back to the ordinary lighting.
    bool global_illumination = false;
    renderer::gpu::Lighting global_lighting{};
};

}  // namespace wh::gpu
