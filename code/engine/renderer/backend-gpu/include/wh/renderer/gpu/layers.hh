// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu layers: which part of the picture each of a frame's ops
// draws, so the presenter can tell the land and the things in the world
// from what is behind them. WA.exe draws no such thing: its picture is the
// same with every effect off.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::renderer::gpu {

// The parts of a frame from the back to the front: the sky and the scenery
// behind the land, the land, the things in the world, the water, what is in
// front of the water (the worms' names, the rain), and the HUD.
enum class Layer : std::uint8_t {
    BACK,
    LAND,
    OBJECT,
    WATER,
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

// Whether a layer's pixels cast the drop shadow: the land and the things in
// the world.
[[nodiscard]] constexpr bool casts_shadow(Layer layer) { return layer == Layer::LAND || layer == Layer::OBJECT; }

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
