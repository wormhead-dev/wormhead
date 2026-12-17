// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/gpu/effects.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace wh::renderer::gpu {

namespace {

std::size_t offset_of(std::int32_t x, std::int32_t y, std::int32_t width) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) + static_cast<std::size_t>(x);
}

void shade(RgbaImage& image, const LayerPlanes& planes, const DropShadow& shadow) {
    constexpr std::size_t RGBA = 4;
    constexpr std::uint32_t WHOLE = 256;

    for (std::int32_t y = 0; y < planes.height; ++y) {
        for (std::int32_t x = 0; x < planes.width; ++x) {
            const std::int64_t from_x = static_cast<std::int64_t>(x) - shadow.right;
            const std::int64_t from_y = static_cast<std::int64_t>(y) - shadow.down;
            const auto layer = static_cast<Layer>(planes.layer.at(offset_of(x, y, planes.width)));
            if (!shadow_falls_on(layer) || from_x < 0 || from_y < 0 || from_x >= planes.width ||
                from_y >= planes.height ||
                planes.cast.at(offset_of(static_cast<std::int32_t>(from_x), static_cast<std::int32_t>(from_y),
                                         planes.width)) == 0) {
                continue;
            }

            const std::size_t at = offset_of(x, y, planes.width) * RGBA;

            for (std::size_t channel = 0; channel < 3; ++channel) {
                std::uint8_t& value = image.pixels.at(at + channel);
                value = static_cast<std::uint8_t>((value * std::min(shadow.kept, WHOLE)) / WHOLE);
            }
        }
    }
}

// The lighting over the colours `image` holds.
void light(RgbaImage& image, const LayerPlanes& planes, const Lighting& lighting, std::span<const Light> lights) {
    constexpr std::size_t RGBA = 4;
    constexpr std::uint32_t BRIGHTEST = 255;

    for (std::int32_t y = 0; y < planes.height; ++y) {
        for (std::int32_t x = 0; x < planes.width; ++x) {
            const auto layer = static_cast<Layer>(planes.layer.at(offset_of(x, y, planes.width)));
            if (!in_world(layer)) {
                continue;
            }

            const std::array<std::uint32_t, 3> taken = light_at(lighting, lights, x, y, layer);
            const std::size_t at = offset_of(x, y, planes.width) * RGBA;

            for (std::size_t channel = 0; channel < 3; ++channel) {
                std::uint8_t& value = image.pixels.at(at + channel);
                value = static_cast<std::uint8_t>(std::min((value * taken.at(channel)) / 256, BRIGHTEST));
            }
        }
    }
}

// Each particle over the world's pixels it covers, in order.
void scatter(RgbaImage& image, const LayerPlanes& planes, const Particles& style, std::span<const Particle> particles) {
    constexpr std::uint32_t WHOLE = 256;
    constexpr std::int32_t FULL = 65536;
    const std::int32_t width = planes.width;
    const std::int32_t height = planes.height;
    const auto overall = static_cast<std::int32_t>(std::min(style.strength, WHOLE));

    for (const Particle& particle : particles.first(std::min(particles.size(), MOST_PARTICLES))) {
        const std::int32_t radius = std::clamp(particle.radius, 1, MOST_PARTICLE_RADIUS);
        const std::int32_t centre_x = std::clamp(particle.x, -PARTICLE_CENTRE_BOUND, PARTICLE_CENTRE_BOUND) / 16;
        const std::int32_t centre_y = std::clamp(particle.y, -PARTICLE_CENTRE_BOUND, PARTICLE_CENTRE_BOUND) / 16;
        const auto strength = static_cast<std::int32_t>(std::min(particle.strength, WHOLE));
        const std::array<std::int32_t, 3> colour{particle.colour.red, particle.colour.green, particle.colour.blue};
        // The pixels the disc can cover, and one more each way for the
        // centre's division rounding toward 0.
        const std::int32_t around = radius + 2;
        for (std::int32_t y = std::max(centre_y - around, 0); y <= std::min(centre_y + around, height - 1); ++y) {
            for (std::int32_t x = std::max(centre_x - around, 0); x <= std::min(centre_x + around, width - 1); ++x) {
                const std::size_t pixel = offset_of(x, y, width);
                const std::uint32_t cover = particle_cover(particle, x, y);
                if (cover == 0 || !in_world(static_cast<Layer>(planes.layer.at(pixel)))) {
                    continue;
                }

                const std::int32_t amount = (strength * static_cast<std::int32_t>(cover) * overall) / 256;

                for (std::size_t channel = 0; channel < 3; ++channel) {
                    std::uint8_t& value = image.pixels.at((pixel * 4) + channel);
                    const std::int32_t under = value;
                    const std::int32_t made = particle.blend == Blend::MIX
                                                  ? under + (((colour.at(channel) - under) * amount) / FULL)
                                                  : std::min(under + ((colour.at(channel) * amount) / FULL), 255);
                    value = static_cast<std::uint8_t>(made);
                }
            }
        }
    }
}

}  // namespace

LayerPlanes::LayerPlanes(std::int32_t columns, std::int32_t rows)
    : width(std::max(columns, 0))
    , height(std::max(rows, 0))
    , layer(static_cast<std::size_t>(width) * static_cast<std::size_t>(height))
    , cast(layer.size()) {}

void LayerPlanes::wrote(std::int32_t x, std::int32_t y, Layer written) {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }

    const std::size_t at = offset_of(x, y, width);
    layer.at(at) = std::to_underlying(written);

    if (casts_shadow(written)) {
        cast.at(at) = 1;
    }
}

void LayerPlanes::new_frame() { std::ranges::fill(cast, std::uint8_t{0}); }

RgbaImage resolved(const IndexedSurface& target, const LayerPlanes& planes, const Palette& palette, const Style& style,
                   const EffectInputs& inputs) {
    RgbaImage image = to_rgba(target.view(), palette);

    if (planes.width == target.width() && planes.height == target.height()) {
        if (style.drop_shadow) {
            shade(image, planes, *style.drop_shadow);
        }

        if (style.lighting) {
            light(image, planes, *style.lighting, inputs.lights);
        }

        if (style.particles) {
            scatter(image, planes, *style.particles, inputs.particles);
        }
    }

    return image;
}

}  // namespace wh::renderer::gpu
