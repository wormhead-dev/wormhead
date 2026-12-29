// SPDX-License-Identifier: GPL-3.0-or-later
// What the shaders read of a frame's lighting: the rig's uniform words and
// the lights' storage buffer.
#pragma once

#include <wh/renderer/gpu/effects.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace wh::gpu {

// The most a lit channel takes, in 256ths, whatever the lighting asks.
inline constexpr std::uint32_t MOST_LIGHT = 1024;

// A lighting's ambient light, in 256ths, and the background's share, held to
// the ranges lighting.hh gives them.
[[nodiscard]] std::array<std::uint32_t, 4> lighting_rig(const renderer::gpu::Lighting& lighting);

// The most a channel takes, in 256ths.
[[nodiscard]] std::uint32_t lighting_most(const renderer::gpu::Lighting& lighting);

// The packed lights of a frame.
struct LightWords {
    std::size_t count = 0;
    std::uint32_t records_offset = 0;  // bytes
    // Whether any recorded light emits, and the bounds of the pixels those
    // lights can reach (inclusive centres +/- their radius).
    bool emits = false;
    std::int32_t left = 0;
    std::int32_t top = 0;
    std::int32_t right = 0;
    std::int32_t bottom = 0;
};

// The light storage buffer in `words`, for a `width` by `height` picture: a
// tile grid of 64-by-64 pixel tiles, each tile's header giving its first
// entry and count in a flat list of light indexes, then the light records
// themselves, four words each: the centre's x and y (held to
// +-LIGHT_CENTRE_BOUND), the radius in the low 16 bits and strength in the
// high 16 bits, and the colour, red in the low byte, then green and blue. The
// shader reads only the tile of the pixel it resolves, so distant lights cost
// nothing per pixel. Without lights or pixels `words` is left empty.
[[nodiscard]] LightWords pack_lights(std::span<const renderer::gpu::Light> lights, std::int32_t width,
                                     std::int32_t height, std::vector<std::uint32_t>& words);

}  // namespace wh::gpu
