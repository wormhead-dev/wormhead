// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu particles: a particle's soft disc, how it is drawn over
// the world or adds its light, and how many a frame shows.
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/particles.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::renderer::FadeState;
using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::to_rgba;
using wh::renderer::gpu::Blend;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::MOST_PARTICLE_RADIUS;
using wh::renderer::gpu::MOST_PARTICLES;
using wh::renderer::gpu::Particle;
using wh::renderer::gpu::PARTICLE_CENTRE_BOUND;
using wh::renderer::gpu::particle_cover;
using wh::renderer::gpu::Particles;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::Style;

namespace {

// A 6 by 5 frame: the back filled with 1, a 2 by 2 object of 2 at (1, 1), a
// HUD pixel of 3 at (4, 3).
struct Scene {
    Scene() {
        for (std::int32_t y = 0; y < 5; ++y) {
            target.fill_run(0, y, 6, 1);
            for (std::int32_t x = 0; x < 6; ++x) {
                planes.wrote(x, y, Layer::BACK);
            }
        }

        for (std::int32_t y = 1; y < 3; ++y) {
            for (std::int32_t x = 1; x < 3; ++x) {
                target.put_pixel(x, y, 2);
                planes.wrote(x, y, Layer::OBJECT);
            }
        }

        target.put_pixel(4, 3, 3);
        planes.wrote(4, 3, Layer::HUD);
        palette.at(1) = {.red = 200, .green = 100, .blue = 51};
        palette.at(2) = {.red = 10, .green = 20, .blue = 30};
        palette.at(3) = {.red = 255, .green = 255, .blue = 255};
    }

    IndexedSurface target{6, 5};
    LayerPlanes planes{6, 5};
    Palette palette{};
};

// The channel `channel` at (x, y) of the Scene's frame with the particles.
std::uint8_t scattered(const Scene& scene, const std::vector<Particle>& particles, std::int32_t x, std::int32_t y,
                       std::size_t channel, std::uint32_t strength = 256, const FadeState& fade = {}) {
    const RgbaImage image =
        resolved(scene.target, scene.planes, scene.palette, {.particles = Particles{.strength = strength}},
                 {.particles = particles, .fade = fade});
    return image.pixels.at((static_cast<std::size_t>((y * 6) + x) * 4) + channel);
}

// A particle of radius 1 on the centre of pixel (x, y).
Particle on_pixel(std::int32_t x, std::int32_t y, wh::assets::Rgb colour, std::uint32_t strength = 256,
                  Blend blend = Blend::MIX) {
    return {.x = (x * 16) + 8, .y = (y * 16) + 8, .radius = 1, .colour = colour, .strength = strength, .blend = blend};
}

}  // namespace

TEST_CASE("a particle covers a soft disc of its radius round its centre", "[effects]") {
    const Particle one{.x = 8, .y = 8, .radius = 1};
    CHECK(particle_cover(one, 0, 0) == 256);
    CHECK(particle_cover(one, 1, 0) == 0);
    CHECK(particle_cover(one, -1, 0) == 0);
    CHECK(particle_cover(one, 0, 1) == 0);
    CHECK(particle_cover(one, 0, -1) == 0);
    // Between two pixels: a little of each.
    const Particle between{.x = 16, .y = 8, .radius = 1};
    CHECK(particle_cover(between, 0, 0) == 192);
    CHECK(particle_cover(between, 1, 0) == 192);
    // Larger: whole inside, its rim fading.
    const Particle two{.x = 88, .y = 88, .radius = 2};
    CHECK(particle_cover(two, 6, 5) == 256);
    CHECK(particle_cover(two, 6, 6) == 256);
    CHECK(particle_cover(two, 7, 5) == 0);
    // A diagonal inside the bounding square but outside the disc is clamped
    // to none; a diagonal inside the disc is whole.
    CHECK(particle_cover({.x = 32, .y = 32, .radius = 2}, 0, 0) == 0);
    CHECK(particle_cover({.x = 24, .y = 24, .radius = 2}, 0, 0) == 256);
    // The radius held to 1..most_particle_radius, the centre to its bound.
    CHECK(particle_cover({.x = 8, .y = 8, .radius = 0}, 0, 0) == 256);
    CHECK(particle_cover({.x = 8, .y = 8, .radius = 0}, 1, 0) == 0);
    CHECK(particle_cover({.x = 0, .y = 8, .radius = 50}, 7, 0) == 248);
    CHECK(particle_cover({.x = 8, .y = 8, .radius = MOST_PARTICLE_RADIUS + 1}, 8, 0) == 0);
    CHECK(particle_cover({.x = 1 << 30, .y = 8, .radius = 1}, 65535, 0) ==
          particle_cover({.x = PARTICLE_CENTRE_BOUND, .y = 8, .radius = 1}, 65535, 0));
    CHECK(particle_cover({.x = PARTICLE_CENTRE_BOUND, .y = 8, .radius = 1}, 65535, 0) == 192);
    CHECK(particle_cover({.x = -(1 << 30), .y = 8, .radius = 1}, -65536, 0) == 192);
}

TEST_CASE("a particle is drawn over the world or adds its light, at its strength", "[effects]") {
    const Scene scene;
    // Over the back: whole, half, at a disc's rim.
    CHECK(scattered(scene, {on_pixel(0, 0, {.red = 0, .green = 0, .blue = 0})}, 0, 0, 0) == 0);
    CHECK(scattered(scene, {on_pixel(0, 0, {.red = 0, .green = 0, .blue = 0})}, 1, 0, 0) == 200);
    const std::vector<Particle> half{on_pixel(0, 0, {.red = 100, .green = 100, .blue = 100}, 128)};
    CHECK(scattered(scene, half, 0, 0, 0) == 150);
    CHECK(scattered(scene, half, 0, 0, 1) == 100);
    CHECK(scattered(scene, half, 0, 0, 2) == 75);
    const std::vector<Particle> rim{{.x = 16, .y = 8, .radius = 1, .colour = {.red = 0, .green = 0, .blue = 0}}};
    CHECK(scattered(scene, rim, 0, 0, 0) == 50);
    CHECK(scattered(scene, rim, 1, 0, 0) == 50);
    // Added to an object, never past 255.
    const std::vector<Particle> glow{on_pixel(1, 1, {.red = 100, .green = 200, .blue = 250}, 256, Blend::ADD)};
    CHECK(scattered(scene, glow, 1, 1, 0) == 110);
    CHECK(scattered(scene, glow, 1, 1, 1) == 220);
    CHECK(scattered(scene, glow, 1, 1, 2) == 255);
    // Never on the HUD; nothing at the style's strength 0; past 256 is 256.
    CHECK(scattered(scene, {on_pixel(4, 3, {.red = 0, .green = 0, .blue = 0})}, 4, 3, 0) == 255);
    CHECK(scattered(scene, half, 0, 0, 0, 0) == 200);
    CHECK(scattered(scene, half, 0, 0, 0, 900) == 150);
    CHECK(scattered(scene, {on_pixel(0, 0, {.red = 100, .green = 100, .blue = 100}, 900)}, 0, 0, 0) == 100);
    // A blending particle leaves the object layer alone, so it never hides
    // a worm; an additive one still lights it.
    const std::vector<Particle> over_object{on_pixel(1, 1, {.red = 0, .green = 0, .blue = 0})};
    CHECK(scattered(scene, over_object, 1, 1, 0) == 10);
    CHECK(scattered(scene, over_object, 1, 1, 1) == 20);
    // Like the presenter, only ADD adds; an unknown blend mixes.
    constexpr auto UNKNOWN = static_cast<Blend>(2);
    CHECK(scattered(scene, {on_pixel(1, 1, {.red = 100}, 256, UNKNOWN)}, 1, 1, 0) == 10);
    CHECK(scattered(scene, {on_pixel(0, 0, {.red = 100}, 256, UNKNOWN)}, 0, 0, 0) == 100);
    CHECK(scattered(scene, {on_pixel(1, 1, {.red = 100, .green = 0, .blue = 0}, 256, Blend::ADD)}, 1, 1, 0) == 110);
    // The palette's flash whitens the particle and the fade darkens its
    // colour before it blends.
    const std::vector<Particle> grey{on_pixel(0, 0, {.red = 100, .green = 100, .blue = 100})};
    CHECK(scattered(scene, grey, 0, 0, 0, 256, FadeState{.screen_flash = 0x10000}) == 255);
    CHECK(scattered(scene, grey, 0, 0, 0, 256, FadeState{.to_black = 0x10000}) == 0);
    CHECK(scattered(scene, grey, 0, 0, 0, 256, FadeState{.to_black = 0x8000}) == 50);
    // Radius out of range is held to 1..most, and a centre far off the frame
    // changes nothing.
    CHECK(scattered(scene, {{.x = 24, .y = 24, .radius = 0, .colour = {.red = 0, .green = 0, .blue = 0}}}, 1, 1, 0) ==
          scattered(scene, {on_pixel(1, 1, {.red = 0, .green = 0, .blue = 0})}, 1, 1, 0));
    const Particle huge{.x = (2 * 16) + 8,
                        .y = (2 * 16) + 8,
                        .radius = MOST_PARTICLE_RADIUS + 42,
                        .colour = {.red = 0, .green = 0, .blue = 0}};
    const Particle widest{.x = huge.x,
                          .y = huge.y,
                          .radius = MOST_PARTICLE_RADIUS,
                          .colour = huge.colour,
                          .strength = huge.strength,
                          .blend = huge.blend};
    CHECK(scattered(scene, {huge}, 5, 4, 0) == scattered(scene, {widest}, 5, 4, 0));
    CHECK(scattered(scene, {huge}, 5, 4, 0) == 0);
    CHECK(scattered(scene, {{.x = 1 << 30, .y = -(1 << 30), .radius = 2, .colour = {.red = 0, .green = 0, .blue = 0}}},
                    0, 0, 0) == 200);
    // Later particles over earlier ones.
    CHECK(scattered(scene,
                    {on_pixel(0, 0, {.red = 0, .green = 0, .blue = 0}),
                     on_pixel(0, 0, {.red = 255, .green = 255, .blue = 255})},
                    0, 0, 0) == 255);
    // Off the frame, or partly: what is on it.
    CHECK(scattered(scene, {{.x = -8, .y = 8, .radius = 2, .colour = {.red = 0, .green = 0, .blue = 0}}}, 0, 0, 0) ==
          0);
    CHECK(scattered(scene, {{.x = 104, .y = 88, .radius = 2, .colour = {.red = 0, .green = 0, .blue = 0}}}, 5, 4, 0) ==
          0);
    // With the style off, none.
    CHECK(resolved(scene.target, scene.planes, scene.palette, Style{}, {.particles = half}).pixels ==
          to_rgba(scene.target.view(), scene.palette).pixels);
}

TEST_CASE("only the first most_particles particles are shown", "[effects]") {
    const Scene scene;
    std::vector<Particle> particles(MOST_PARTICLES, on_pixel(100, 100, {.red = 0, .green = 0, .blue = 0}));
    particles.push_back(on_pixel(0, 0, {.red = 0, .green = 0, .blue = 0}));
    CHECK(scattered(scene, particles, 0, 0, 0) == 200);
    particles.erase(particles.begin());
    CHECK(scattered(scene, particles, 0, 0, 0) == 0);
}
