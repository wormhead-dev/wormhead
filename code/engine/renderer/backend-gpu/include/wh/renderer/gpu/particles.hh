// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu particles -- WORMHEAD's own soft particles over the
// world: the embers, dust and splashes the match view throws, drawn over
// what is under them or adding their light to it. Integer throughout, so the
// device's resolve pass equals resolved() exactly. The CPU renderer never
// runs them.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <cstddef>
#include <cstdint>

namespace wh::renderer::gpu {

// How a particle meets what is under it: drawn over it, or its light added
// to it.
enum class Blend : std::uint8_t {
    MIX,
    ADD,
};

// A particle on the target: its centre in 16ths of a pixel (held to
// +-PARTICLE_CENTRE_BOUND), its radius in pixels (1..MOST_PARTICLE_RADIUS),
// its colour, its strength in 256ths (at most 256) and its blend.
struct Particle {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::int32_t radius = 1;
    assets::Rgb colour{.red = 255, .green = 255, .blue = 255};
    std::uint32_t strength = 256;
    Blend blend = Blend::MIX;

    friend bool operator==(const Particle&, const Particle&) = default;
};

inline constexpr std::int32_t MOST_PARTICLE_RADIUS = 8;
inline constexpr std::int32_t PARTICLE_CENTRE_BOUND = 1 << 20;
// The particles a frame shows: the first MOST_PARTICLES; the rest are left
// out.
inline constexpr std::size_t MOST_PARTICLES = 256;

// The particles drawn at `strength` 256ths of their own (at most 256).
struct Particles {
    std::uint32_t strength = 256;

    friend bool operator==(const Particles&, const Particles&) = default;
};

// How much of pixel (x, y) `particle` covers, in 256ths: with the pixel's
// centre (dx, dy) 16ths from the particle's and r its radius in 16ths, none
// unless |dx| < r and |dy| < r, else min(256, max(0, r^2 - dx^2 - dy^2) * 16
// / r), a disc whose rim fades over about half a pixel.
[[nodiscard]] std::uint32_t particle_cover(const Particle& particle, std::int32_t x, std::int32_t y);

}  // namespace wh::renderer::gpu
