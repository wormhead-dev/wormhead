// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu layers: which part of a frame's ops draws each pixel, so
// the presenter can tell the land and the things in the world from what is
// behind them. WA.exe draws no such thing: its picture is the same with every
// effect off.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::renderer::gpu {

// The parts of a frame from the back to the front: the sky and the scenery
// behind the land, the land, the things in the world, the water, what is in
// front of the water (the worms' names, the rain), and the HUD. Two values
// keep the effects' two views apart:
// - WATER_SHADOW is water for effects, and still takes the drop shadow as
//   the water behind the land does;
// - READABLE is readable text and marks that would otherwise be objects: the
//   radiance cascades' sky enclosure dims them with the world around them,
//   while they take no ordinary lighting, radiance or particles and still
//   cast the drop shadow as the things in the world do. Readable draws
//   already in front of the water or in the HUD keep their FRONT or HUD
//   layer and cast nothing.
enum class Layer : std::uint8_t {
    BACK,
    LAND,
    OBJECT,
    WATER,
    WATER_SHADOW,
    READABLE,
    FRONT,
    HUD,
};

// The frame's ops from `first_op` on draw `layer`, up to the next mark's.
// The ops before a frame's first mark draw BACK.
struct LayerMark {
    std::size_t first_op = 0;
    Layer layer = Layer::BACK;

    friend bool operator==(const LayerMark&, const LayerMark&) = default;
};

// Whether a layer's pixels cast the drop shadow: the land, the things in the
// world and readable marks.
[[nodiscard]] constexpr bool casts_shadow(Layer layer) {
    return layer == Layer::LAND || layer == Layer::OBJECT || layer == Layer::READABLE;
}

// Whether the drop shadow falls on a layer's pixels: the background and the
// water behind the land.
[[nodiscard]] constexpr bool shadow_falls_on(Layer layer) {
    return layer == Layer::BACK || layer == Layer::WATER_SHADOW;
}

// Whether the effects (lighting, fog, land shading, particles and bloom)
// work on a layer's pixels: the world's (back, land, objects, water), never
// the front layer or the HUD. READABLE marks keep no lighting, radiance or
// particles, but the radiance cascades' sky enclosure dims them with the
// world around them.
[[nodiscard]] constexpr bool in_world(Layer layer) {
    return layer == Layer::BACK || layer == Layer::LAND || layer == Layer::OBJECT || layer == Layer::WATER ||
           layer == Layer::WATER_SHADOW;
}

// The drop shadow: the land and the things in the world cast a darker copy
// of themselves `right` and `down` pixels of the picture away onto the
// background behind them, which keeps `kept` 256ths of its colour (at most
// 256) there. Whatever covers the background, the water or the HUD, has
// none.
struct DropShadow {
    std::int32_t right = 2;
    std::int32_t down = 2;
    std::uint32_t kept = 128;

    friend bool operator==(const DropShadow&, const DropShadow&) = default;
};

}  // namespace wh::renderer::gpu
