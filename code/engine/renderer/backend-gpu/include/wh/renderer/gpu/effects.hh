// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu effects -- what WA.exe's picture does not have, drawn
// over the exact classic colours. The effects work on the palette's colours
// with the layer planes the ops marked (layers.hh): the drop shadow first,
// and later the other effects in the pipeline's fixed order. resolved() is
// the CPU specification the device is held to, byte for byte; with no effect
// on it is to_rgba's picture of the target, pixel for pixel.
#pragma once

#include <wh/renderer/frame/indexed_frame.hh>
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/lighting.hh>
#include <wh/renderer/gpu/particles.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace wh::renderer::gpu {

// A frame's layer planes, a byte a pixel row by row: the layer whose op last
// wrote each pixel (BACK where none did), and 1 where a land, object or
// readable op wrote it this frame.
struct LayerPlanes {
    LayerPlanes(std::int32_t columns, std::int32_t rows);

    // A pixel the ops wrote with the layer in force. A coordinate outside
    // the plane is ignored.
    void wrote(std::int32_t x, std::int32_t y, Layer layer);
    // A new frame: nothing cast yet.
    void new_frame();

    std::int32_t width = 0;
    std::int32_t height = 0;
    std::vector<std::uint8_t> layer;  // Layer
    std::vector<std::uint8_t> cast;
};

// The effects on: none is WA.exe's own look.
struct Style {
    std::optional<DropShadow> drop_shadow{};
    std::optional<Lighting> lighting{};
    std::optional<Particles> particles{};
    std::optional<Bloom> bloom{};
};

// The terrain the radiance cascades' sky light reads, in map pixels (GPU
// only): one byte per map pixel, nonzero where static terrain casts sky
// shadows; `revision` changes when those bytes change. `left` and `top` are
// the map coordinates of the picture's (0, 0) pixel, so the sky grid stays
// anchored to the map as the camera moves.
struct SkyDirtyRect {
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
};

struct SkyTerrain {
    std::span<const std::uint8_t> pixels{};
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t stride = 0;
    std::uint64_t revision = 0;
    std::int32_t left = 0;
    std::int32_t top = 0;
    // Optional producer hint: the map rectangle whose bytes changed in this
    // revision. Used only when the revision follows the previous one by one;
    // otherwise the presenter finds changed bytes by scanning the map.
    std::optional<SkyDirtyRect> dirty{};
};

// What the effects read besides the pixels: the lights this frame shows
// (the match view's, from the match's explosions and fires), in the target's
// pixels; the particles this frame shows (the match view's), oldest first, in
// the target's 16ths of a pixel; the palette fade the frame applies, which
// the particles follow as palette colours do; and the sky's terrain mask.
struct EffectInputs {
    std::vector<Light> lights{};
    std::vector<Particle> particles{};
    FadeState fade{};
    SkyTerrain sky{};
};

// The target in the palette's colours (to_rgba's layout, alpha 255) with the
// style's effects. The planes must be the target's size; with planes of
// another size no effect is applied and the palette colours are returned.
// - The drop shadow: a pixel the shadow falls on (shadow_falls_on()) keeps
//   `kept` 256ths of each channel when a caster wrote the pixel `right` and
//   `down` before it, at most 256.
// - The lighting, after the drop shadow: light_at() multiplies each world
//   pixel's channels by the light that reaches it.
// - The particles, after the lighting: each particle over the world is drawn
//   over what is under it or adds its light, in order, its colour whitened and
//   darkened by the fade; a blending particle is left off the object layer so
//   it never hides a worm.
// - The bloom, after the particles: bloom() adds the bright part of the
//   world, blurred on the coarse grid. With bloom active, the lit and
//   particle colours keep their 16-bit range until the final add-back.
[[nodiscard]] RgbaImage resolved(const IndexedSurface& target, const LayerPlanes& planes, const Palette& palette,
                                 const Style& style = {}, const EffectInputs& inputs = {});

}  // namespace wh::renderer::gpu
