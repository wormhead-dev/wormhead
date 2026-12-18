// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu lighting -- WORMHEAD's lighting over the palette's
// colours: a dusky ambient light over the world and the light this frame's
// explosions and fires give near them. Integer throughout, so the device's
// resolve pass equals light_at() and resolved() exactly. The CPU renderer
// never runs it.
#pragma once

#include <wh/assets/pictures/rgb.hh>
#include <wh/renderer/gpu/layers.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::renderer::gpu {

// How the lighting lights the frame: each channel of a world pixel is
// multiplied by the light that reaches it, in 256ths, 256 leaving it as
// WA.exe draws it. That light is the ambient light, everywhere, plus what
// this frame's lights give there, at most `most` (256..1024). The background
// (the sky and the scenery) takes `back_share` 256ths of the lights, the rest
// of the world all of it; nothing off the world (in_world()) is lit. The
// ambient light is never under least_ambient, so no worm, mine or land edge
// goes dark.
struct Lighting {
    std::array<std::uint32_t, 3> ambient{208, 208, 224};
    std::uint32_t back_share = 96;
    std::uint32_t most = 288;

    friend bool operator==(const Lighting&, const Lighting&) = default;
};

inline constexpr std::uint32_t LEAST_AMBIENT = 128;

// A light the frame shows, in the target's pixels: its centre (at most
// LIGHT_CENTRE_BOUND either way), how far its light reaches (at most
// MOST_LIGHT_RADIUS), its colour, and its strength in 256ths (at most 256).
struct Light {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t radius = 0;
    assets::Rgb colour{.red = 255, .green = 255, .blue = 255};
    std::uint32_t strength = 256;

    friend bool operator==(const Light&, const Light&) = default;
};

inline constexpr std::int32_t MOST_LIGHT_RADIUS = 1024;
inline constexpr std::int32_t LIGHT_CENTRE_BOUND = 65536;
// The lights a frame shows: the first ones; the rest are left out. Kept well
// above any ordinary match's fire count; they are uploaded to a storage
// buffer, not a fixed uniform array.
inline constexpr std::size_t MOST_LIGHTS = 4096;

// How much of `light` reaches pixel (x, y), in 256ths: none at its radius and
// past it, rising to 256 at its centre as the square of
// (r^2 - d^2) * 256 / r^2, in whole 256ths (d the pixel's distance from the
// centre, r the radius), in 32-bit unsigned arithmetic.
[[nodiscard]] std::uint32_t light_reach(const Light& light, std::int32_t x, std::int32_t y);

// The light pixel (x, y) takes, per channel in 256ths: for a world pixel the
// ambient light, plus what the first MOST_LIGHTS lights give there (the
// background's share of it only), held to `most`; off the world, 256 each.
[[nodiscard]] std::array<std::uint32_t, 3> light_at(const Lighting& lighting, std::span<const Light> lights,
                                                    std::int32_t x, std::int32_t y, Layer layer);

}  // namespace wh::renderer::gpu
