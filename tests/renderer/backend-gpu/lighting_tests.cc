// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu lighting: a light's fall-off, the ambient light, what the
// lights give near them, their limit, and how the lighting meets each layer.
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/lighting.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::to_rgba;
using wh::renderer::gpu::in_world;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::Light;
using wh::renderer::gpu::light_at;
using wh::renderer::gpu::light_reach;
using wh::renderer::gpu::Lighting;
using wh::renderer::gpu::MOST_LIGHT_RADIUS;
using wh::renderer::gpu::MOST_LIGHTS;
using wh::renderer::gpu::resolved;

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

// The channel `channel` at (x, y) of the scene's frame lit by `lighting`
// and `lights`.
std::uint8_t lit(const Scene& scene, const Lighting& lighting, const std::vector<Light>& lights, std::int32_t x,
                 std::int32_t y, std::size_t channel = 0) {
    const RgbaImage image =
        resolved(scene.target, scene.planes, scene.palette, {.lighting = lighting}, {.lights = lights});
    return image.pixels.at((static_cast<std::size_t>((y * 6) + x) * 4) + channel);
}

}  // namespace

TEST_CASE("a light reaches its centre whole, less and less out to its radius, and nothing past it", "[effects]") {
    const Light light{.x = 10, .y = 20, .radius = 16};
    CHECK(light_reach(light, 10, 20) == 256);
    // d^2 = 64 of r^2 = 256: (192 * 256 / 256)^2 / 256 = 144.
    CHECK(light_reach(light, 18, 20) == 144);
    CHECK(light_reach(light, 10, 12) == 144);
    CHECK(light_reach(light, 25, 20) == 3);  // d^2 = 225: 31^2 / 256
    CHECK(light_reach(light, 26, 20) == 0);
    CHECK(light_reach(light, 22, 32) == 0);  // in the square, out of the circle
    CHECK(light_reach(light, -100, 20) == 0);
    // No radius, a negative one; one past the limit is the limit.
    CHECK(light_reach({.x = 0, .y = 0, .radius = 0}, 0, 0) == 0);
    CHECK(light_reach({.x = 0, .y = 0, .radius = -5}, 0, 0) == 0);
    const Light widest{.x = 0, .y = 0, .radius = MOST_LIGHT_RADIUS};
    CHECK(light_reach({.x = 0, .y = 0, .radius = 5000}, 1023, 0) == light_reach(widest, 1023, 0));
    CHECK(light_reach({.x = 0, .y = 0, .radius = 5000}, 1024, 0) == 0);
    // A centre far off is held at the bound.
    CHECK(light_reach({.x = 1 << 30, .y = 0, .radius = 1024}, 65536, 0) == 256);
}

TEST_CASE("with no light, the ambient light dims each channel, never under its floor, never the HUD", "[effects]") {
    const Scene scene;
    const Lighting lighting{};
    CHECK(lit(scene, lighting, {}, 0, 0, 0) == 162);  // 200 * 208 / 256
    CHECK(lit(scene, lighting, {}, 0, 0, 1) == 81);
    CHECK(lit(scene, lighting, {}, 0, 0, 2) == 44);  // 51 * 224 / 256
    CHECK(lit(scene, lighting, {}, 4, 3, 0) == 255);
    // An ambient light under least_ambient is least_ambient; over 256 is 256.
    CHECK(lit(scene, {.ambient = {0, 0, 0}}, {}, 0, 0, 0) == 100);
    CHECK(lit(scene, {.ambient = {900, 256, 256}}, {}, 0, 0, 0) == 200);
}

TEST_CASE("a light brightens what is near it, the background by its share, up to the most", "[effects]") {
    const Scene scene;
    const Lighting lighting{};
    const std::vector<Light> white{Light{.x = 1, .y = 1, .radius = 8}};
    // The object at the centre takes 208 + 255, held at 288.
    CHECK(lit(scene, lighting, white, 1, 1, 0) == 11);
    // The back at (0, 0): reach 240, 239 of light, 96 / 256 of it, 297,
    // held at 288.
    CHECK(lit(scene, lighting, white, 0, 0, 0) == 225);
    CHECK(lit(scene, lighting, white, 5, 4, 0) == 189);
    // The HUD is never lit.
    CHECK(lit(scene, lighting, white, 4, 3, 0) == 255);
    // A coloured light lights its own channels; no strength, nothing.
    const std::vector<Light> red{Light{.x = 1, .y = 1, .radius = 8, .colour = {.red = 255}}};
    CHECK(lit(scene, lighting, red, 1, 1, 0) == 11);
    CHECK(lit(scene, lighting, red, 1, 1, 1) == 16);  // 20 * 208 / 256
    CHECK(lit(scene, lighting, {Light{.x = 1, .y = 1, .radius = 8, .strength = 0}}, 1, 1, 0) == 8);
    // A strength past 256 is 256; a channel lit past 255 is 255; the most
    // is at least 256 and at most 1024.
    CHECK(lit(scene, lighting, {Light{.x = 1, .y = 1, .radius = 8, .strength = 900}}, 1, 1, 0) == 11);
    CHECK(lit(scene, {.most = 5000}, {white.front(), white.front(), white.front()}, 0, 0, 0) == 255);
    CHECK(lit(scene, {.ambient = {0, 0, 0}, .most = 0}, white, 1, 1, 0) == 10);
    // A dark pixel shows the most of 1024 apart from the default 288:
    // three white lights give 208 + 3 * 255 = 973 (red and green) and
    // 224 + 3 * 255 = 989 (blue), under the most.
    const std::vector<Light> three{white.front(), white.front(), white.front()};
    const Lighting high{.most = 1024};
    CHECK(light_at(high, three, 1, 1, Layer::OBJECT) == std::array<std::uint32_t, 3>{973, 973, 989});
    CHECK(lit(scene, high, three, 1, 1, 0) == 38);      // 10 * 973 / 256
    CHECK(lit(scene, lighting, three, 1, 1, 0) == 11);  // held to 288
}

TEST_CASE("many lights add without overflowing and hold to the most", "[effects]") {
    const Scene scene;
    // 257 white lights contribute 257 * 255 * 65536 and one (1, 1, 1) light
    // adds the last 65536: the sum is 2^32, which wrapped to nothing in a
    // 32-bit accumulator.
    std::vector<Light> lights(257, Light{.x = 1, .y = 1, .radius = 8});
    lights.push_back(Light{.x = 1, .y = 1, .radius = 8, .colour = {.red = 1, .green = 1, .blue = 1}});
    const Lighting high{.most = 1024};
    CHECK(light_at(high, lights, 1, 1, Layer::OBJECT) == std::array<std::uint32_t, 3>{1024, 1024, 1024});
    CHECK(lit(scene, high, lights, 1, 1, 0) == 40);  // 10 * 1024 / 256
}

TEST_CASE("only the first MOST_LIGHTS lights are shown", "[effects]") {
    const Scene scene;
    std::vector<Light> lights(MOST_LIGHTS, Light{.x = 100, .y = 100, .radius = 8});
    lights.push_back(Light{.x = 1, .y = 1, .radius = 8});
    CHECK(lit(scene, Lighting{}, lights, 1, 1, 0) == 8);  // 10 * 208 / 256
    lights.erase(lights.begin());
    CHECK(lit(scene, Lighting{}, lights, 1, 1, 0) == 11);
}

TEST_CASE("the lighting takes each pixel's channels by the light light_at() gives it", "[effects]") {
    const Scene scene;
    const Lighting lighting{.ambient = {150, 200, 250}, .back_share = 40, .most = 600};
    const std::vector<Light> lights{Light{.x = 2, .y = 1, .radius = 5, .colour = {.red = 90, .green = 200, .blue = 30}},
                                    Light{.x = 5, .y = 4, .radius = 3, .strength = 100}};
    const auto image = resolved(scene.target, scene.planes, scene.palette, {.lighting = lighting}, {.lights = lights});
    const auto classic = to_rgba(scene.target.view(), scene.palette);

    for (std::int32_t y = 0; y < 5; ++y) {
        for (std::int32_t x = 0; x < 6; ++x) {
            const std::size_t pixel = (static_cast<std::size_t>(y) * 6) + static_cast<std::size_t>(x);
            const auto layer = static_cast<Layer>(scene.planes.layer.at(pixel));
            const auto taken = light_at(lighting, lights, x, y, layer);

            for (std::size_t channel = 0; channel < 3; ++channel) {
                const std::size_t at = (pixel * 4) + channel;
                INFO("(" << x << ", " << y << ") channel " << channel);
                CHECK(image.pixels.at(at) ==
                      std::min<std::uint32_t>((classic.pixels.at(at) * taken.at(channel)) / 256, 255));
            }
        }
    }

    CHECK(light_at(lighting, lights, 4, 3, Layer::HUD) == std::array<std::uint32_t, 3>{256, 256, 256});
    CHECK(light_at(lighting, lights, 2, 1, Layer::FRONT) == std::array<std::uint32_t, 3>{256, 256, 256});
}

TEST_CASE("the lighting works on the world, not on what is drawn in front of it", "[effects]") {
    CHECK(in_world(Layer::BACK));
    CHECK(in_world(Layer::LAND));
    CHECK(in_world(Layer::OBJECT));
    CHECK(in_world(Layer::WATER));
    CHECK(in_world(Layer::WATER_SHADOW));
    CHECK_FALSE(in_world(Layer::READABLE));
    CHECK_FALSE(in_world(Layer::FRONT));
    CHECK_FALSE(in_world(Layer::HUD));
}
