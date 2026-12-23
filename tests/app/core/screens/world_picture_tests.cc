// SPDX-License-Identifier: GPL-3.0-or-later
// A world's picture draws its ops by the layers they mark, shows the drop
// shadow the land and the things cast on the background and blooms the
// world's bright pixels when asked. Once it takes the CPU's frames it shows
// them as it shows the GPU's, with no shadow or bloom, and it refuses a frame
// of the other backend's. Pictures of one world switch together. Without a
// GPU the tests skip.
#include <app_access.hh>
#include <screens/world_picture.hh>

#include <wh/game/world/draw_backend.hh>
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/window.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::app::WorldEffects;
using wh::app::WorldPicture;
using wh::game::DrawBackend;
using wh::game::WorldPixels;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::gpu::Blend;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::EffectInputs;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::Light;
using wh::renderer::gpu::Lighting;
using wh::renderer::gpu::Particle;
using wh::renderer::gpu::Particles;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::Style;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::PixelSize;

namespace {

constexpr PixelSize SIZE{.width = 16, .height = 12};
constexpr ClipRect WHOLE{.left = 0, .top = 0, .right = SIZE.width, .bottom = SIZE.height};
// A block of land, and where its shadow falls on the sky beside and under it.
constexpr ClipRect LAND{.left = 4, .top = 3, .right = 8, .bottom = 6};
constexpr std::int32_t SHADED_X = 9;
constexpr std::int32_t SHADED_Y = 7;
constexpr std::uint8_t SKY = 1;
constexpr std::uint8_t GROUND = 2;
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::size_t CHANNELS = 4;

Palette make_palette() {
    Palette palette{};
    palette.at(SKY) = {.red = 200, .green = 100, .blue = 51};
    palette.at(GROUND) = {.red = 30, .green = 160, .blue = 40};
    return palette;
}

// The sky, then the land over it, shown with `shadow`: the screen's colours
// of the pixel (x, y).
std::array<std::uint8_t, 3> shown_at(const std::optional<DropShadow>& shadow, std::int32_t x, std::int32_t y) {
    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    frame.ops.emplace_back(Fill{.area = LAND, .colour = GROUND});
    const std::vector<LayerMark> marks{{.first_op = 1, .layer = Layer::LAND}};

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(picture.draw(commands,
                      {.texture = screen.get(),
                       .width = static_cast<std::uint32_t>(SIZE.width),
                       .height = static_cast<std::uint32_t>(SIZE.height)},
                      WHOLE, frame, make_palette(),
                      {.layers = marks,
                       .shadow = shadow,
                       .lighting = std::nullopt,
                       .particles = std::nullopt,
                       .bloom = std::nullopt,
                       .inputs = nullptr}));
    must(commands.submit());
    const std::vector<std::uint8_t> bytes = read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    const auto at = static_cast<std::size_t>((y * SIZE.width) + x) * CHANNELS;
    return {bytes.at(at), bytes.at(at + 1), bytes.at(at + 2)};
}

// The same sky and land as the GPU's ops draw them, drawn by the CPU.
IndexedSurface drawn_by_cpu(const PixelSize& size) {
    IndexedSurface surface(size.width, size.height);
    for (std::int32_t y = 0; y < size.height; ++y) {
        surface.fill_run(0, y, size.width, SKY);
    }

    for (std::int32_t y = LAND.top; y < LAND.bottom; ++y) {
        surface.fill_run(LAND.left, y, LAND.right - LAND.left, GROUND);
    }

    return surface;
}

FrameOps drawn_by_gpu() {
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    frame.ops.emplace_back(Fill{.area = LAND, .colour = GROUND});
    return frame;
}

// `drawn` through `picture` on a screen of the picture's size, with the
// drop shadow asked for: the screen's bytes, or why it wasn't drawn.
std::expected<std::vector<std::uint8_t>, std::string> shown(const GPU& gpu, WorldPicture& picture,
                                                            const WorldPixels& drawn) {
    const GPUTexture screen = target_texture(gpu, FORMAT, picture.width(), picture.height());
    const std::vector<LayerMark> marks{{.first_op = 1, .layer = Layer::LAND}};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    auto done =
        picture.draw(commands,
                     {.texture = screen.get(),
                      .width = static_cast<std::uint32_t>(picture.width()),
                      .height = static_cast<std::uint32_t>(picture.height())},
                     {.left = 0, .top = 0, .right = picture.width(), .bottom = picture.height()}, drawn, make_palette(),
                     {.layers = marks,
                      .shadow = DropShadow{},
                      .lighting = std::nullopt,
                      .particles = std::nullopt,
                      .bloom = std::nullopt,
                      .inputs = nullptr});
    must(commands.submit());
    if (!done) {
        return std::unexpected(std::move(done.error()));
    }

    return read_back(gpu, screen.get(), picture.width(), picture.height(), CHANNELS);
}

}  // namespace

TEST_CASE("a world's picture shows the land's drop shadow on the sky when asked, and not otherwise", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::array<std::uint8_t, 3> sky{200, 100, 51};
    const std::array<std::uint8_t, 3> half_sky{100, 50, 25};
    const std::array<std::uint8_t, 3> ground{30, 160, 40};
    CHECK(shown_at(std::nullopt, SHADED_X, SHADED_Y) == sky);
    CHECK(shown_at(DropShadow{}, SHADED_X, SHADED_Y) == half_sky);
    // The land itself, and the sky beyond the shadow, as they are.
    CHECK(shown_at(DropShadow{}, LAND.left, LAND.top) == ground);
    CHECK(shown_at(DropShadow{}, LAND.right + 2, LAND.bottom + 2) == sky);
}

TEST_CASE("a world's picture with global illumination on takes the default ambient light with no lights", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    const Palette palette = make_palette();
    const auto draw = [&](const WorldEffects& effects) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, frame, palette, effects));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };
    const std::vector<std::uint8_t> lit = draw({.layers = {},
                                                .shadow = std::nullopt,
                                                .lighting = Lighting{},
                                                .particles = std::nullopt,
                                                .bloom = std::nullopt,
                                                .inputs = nullptr});
    const std::vector<std::uint8_t> radiant = draw({.layers = {},
                                                    .shadow = std::nullopt,
                                                    .lighting = std::nullopt,
                                                    .particles = std::nullopt,
                                                    .bloom = std::nullopt,
                                                    .inputs = nullptr,
                                                    .global_illumination = true});
    CHECK(radiant == lit);
    CHECK_FALSE(picture.fallback_reason());
    // The CPU draws the same picture, with no effects at all.
    REQUIRE(picture.use(gpu.device, DrawBackend::CPU, "the test's world"));
    const IndexedSurface pixels = drawn_by_cpu(SIZE);
    const auto shown_on_cpu = [&](bool global_illumination) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, std::cref(pixels), palette,
                          {.layers = {},
                           .shadow = std::nullopt,
                           .lighting = std::nullopt,
                           .particles = std::nullopt,
                           .bloom = std::nullopt,
                           .inputs = nullptr,
                           .global_illumination = global_illumination}));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };
    CHECK(shown_on_cpu(true) == shown_on_cpu(false));
}

TEST_CASE("a world's picture reports a global illumination fallback separately and keeps ordinary lighting", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    const Palette palette = make_palette();
    const EffectInputs inputs{.lights = {Light{.x = 8, .y = 6, .radius = 6}}};
    const Style style{.lighting = Lighting{}};
    IndexedSurface target(SIZE.width, SIZE.height);
    LayerPlanes planes(SIZE.width, SIZE.height);
    for (std::int32_t y = 0; y < SIZE.height; ++y) {
        for (std::int32_t x = 0; x < SIZE.width; ++x) {
            target.put_pixel(x, y, SKY);
            planes.wrote(x, y, Layer::BACK);
        }
    }

    const RgbaImage expected = resolved(target, planes, palette, style, inputs);
    const auto draw = [&](bool global_illumination) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, frame, palette,
                          {.layers = {},
                           .shadow = std::nullopt,
                           .lighting = Lighting{},
                           .particles = std::nullopt,
                           .bloom = std::nullopt,
                           .inputs = &inputs,
                           .global_illumination = global_illumination}));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };

    wh::app::test::AppAccess::refuse_global_illumination(picture);
    for (int frame_number = 0; frame_number < 2; ++frame_number) {
        INFO("frame " << frame_number);
        if (frame_number == 1) {
            wh::app::test::AppAccess::allow_global_illumination(picture);
        }

        CHECK(draw(true) == expected.pixels);
        CHECK(picture.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(picture.fallback_reason());
    }

    CHECK(draw(false) == expected.pixels);
    CHECK_FALSE(picture.fallback_reason());
}

TEST_CASE("a world's picture reports a global illumination fallback with ordinary lighting off", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    const Palette palette = make_palette();
    const EffectInputs inputs{.lights = {Light{.x = 8, .y = 6, .radius = 6}}};
    IndexedSurface target(SIZE.width, SIZE.height);
    LayerPlanes planes(SIZE.width, SIZE.height);
    for (std::int32_t y = 0; y < SIZE.height; ++y) {
        for (std::int32_t x = 0; x < SIZE.width; ++x) {
            target.put_pixel(x, y, SKY);
            planes.wrote(x, y, Layer::BACK);
        }
    }

    const RgbaImage expected = resolved(target, planes, palette, Style{.lighting = Lighting{}}, inputs);
    const RgbaImage plain = resolved(target, planes, palette, Style{}, inputs);
    const auto draw = [&](bool global_illumination) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, frame, palette,
                          {.layers = {},
                           .shadow = std::nullopt,
                           .lighting = std::nullopt,
                           .particles = std::nullopt,
                           .bloom = std::nullopt,
                           .inputs = &inputs,
                           .global_illumination = global_illumination}));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };

    wh::app::test::AppAccess::refuse_global_illumination(picture);
    for (int frame_number = 0; frame_number < 2; ++frame_number) {
        INFO("frame " << frame_number);
        if (frame_number == 1) {
            wh::app::test::AppAccess::allow_global_illumination(picture);
        }

        CHECK(draw(true) == expected.pixels);
        CHECK(picture.global_illumination_fallback_reason() == "radiance cascade allocation failed");
        CHECK_FALSE(picture.fallback_reason());
    }

    CHECK(draw(false) == plain.pixels);
    CHECK_FALSE(picture.fallback_reason());
}

TEST_CASE("a world's picture lights and draws particles only when its effects are on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    const Palette palette = make_palette();
    const auto draw = [&](const WorldEffects& effects) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, frame, palette, effects));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };
    const auto colour_at = [](const std::vector<std::uint8_t>& bytes, std::int32_t x, std::int32_t y) {
        const auto at = static_cast<std::size_t>((y * SIZE.width) + x) * CHANNELS;
        return std::array<std::uint8_t, 3>{bytes.at(at), bytes.at(at + 1), bytes.at(at + 2)};
    };

    const std::vector<std::uint8_t> plain = draw({});
    CHECK(colour_at(plain, 8, 4) == std::array<std::uint8_t, 3>{200, 100, 51});
    const std::vector<std::uint8_t> lit = draw({.layers = {},
                                                .shadow = std::nullopt,
                                                .lighting = Lighting{},
                                                .particles = std::nullopt,
                                                .bloom = std::nullopt,
                                                .inputs = nullptr});
    CHECK(lit != plain);
    CHECK(colour_at(lit, 8, 4) == std::array<std::uint8_t, 3>{162, 81, 44});
    const EffectInputs particles{
        .particles = {
            Particle{.x = ((8 * 16) + 8), .y = ((4 * 16) + 8), .radius = 2, .colour = {0, 0, 0}, .blend = Blend::MIX}}};
    const std::vector<std::uint8_t> scattered = draw({.layers = {},
                                                      .shadow = std::nullopt,
                                                      .lighting = std::nullopt,
                                                      .particles = Particles{},
                                                      .bloom = std::nullopt,
                                                      .inputs = &particles});
    CHECK(scattered != plain);
    CHECK(colour_at(scattered, 8, 4) == std::array<std::uint8_t, 3>{0, 0, 0});
}

TEST_CASE("a world's picture blooms the world's bright pixels on the GPU when asked", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t BRIGHT = 2;
    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    Palette palette = make_palette();
    palette.at(BRIGHT) = {.red = 255, .green = 255, .blue = 255};
    FrameOps frame;
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = SKY});
    Pixels pixel;
    pixel.pixels.push_back({.x = 8, .y = 4, .colour = BRIGHT});
    frame.ops.emplace_back(std::move(pixel));
    const auto drawn_with = [&](std::optional<Bloom> bloom) {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(picture.draw(commands,
                          {.texture = screen.get(),
                           .width = static_cast<std::uint32_t>(SIZE.width),
                           .height = static_cast<std::uint32_t>(SIZE.height)},
                          WHOLE, frame, palette,
                          {.layers = {},
                           .shadow = std::nullopt,
                           .lighting = std::nullopt,
                           .particles = std::nullopt,
                           .bloom = bloom}));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    };
    const auto pixel_at = [](const std::vector<std::uint8_t>& bytes, std::int32_t x, std::int32_t y) {
        const auto at = static_cast<std::size_t>((y * SIZE.width) + x) * CHANNELS;
        return std::array<std::uint8_t, 3>{bytes.at(at), bytes.at(at + 1), bytes.at(at + 2)};
    };

    const std::vector<std::uint8_t> plain = drawn_with(std::nullopt);
    const std::vector<std::uint8_t> bloomed =
        drawn_with(Bloom{.threshold = 200, .cell = 1, .radius = 1, .strength = 256});
    CHECK(pixel_at(plain, 8, 4) == std::array<std::uint8_t, 3>{255, 255, 255});
    CHECK(pixel_at(plain, 9, 4) == std::array<std::uint8_t, 3>{200, 100, 51});
    CHECK(pixel_at(bloomed, 8, 4) == std::array<std::uint8_t, 3>{255, 255, 255});
    const std::array<std::uint8_t, 3> next = pixel_at(bloomed, 9, 4);
    CHECK(next.at(0) > 200);
    CHECK(next.at(1) > 100);
    CHECK(next.at(2) > 51);
}

TEST_CASE("a world's picture that takes the CPU's frames shows them as the GPU's, with no drop shadow", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    WorldPicture on_gpu = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    // The GPU's frame without its shadow or bloom: the frame shown is the CPU's.
    const std::vector<std::uint8_t> unshaded = [&] {
        const GPUTexture screen = target_texture(gpu, FORMAT, SIZE.width, SIZE.height);
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(on_gpu.draw(commands,
                         {.texture = screen.get(),
                          .width = static_cast<std::uint32_t>(SIZE.width),
                          .height = static_cast<std::uint32_t>(SIZE.height)},
                         WHOLE, drawn_by_gpu(), make_palette()));
        must(commands.submit());
        return read_back(gpu, screen.get(), SIZE.width, SIZE.height, CHANNELS);
    }();

    WorldPicture on_cpu = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    CHECK(on_cpu.backend() == DrawBackend::SDL);
    REQUIRE(on_cpu.use(gpu.device, DrawBackend::CPU, "the test's world"));
    CHECK(on_cpu.backend() == DrawBackend::CPU);
    CHECK(on_cpu.width() == SIZE.width);
    CHECK(on_cpu.height() == SIZE.height);
    const IndexedSurface pixels = drawn_by_cpu(SIZE);
    CHECK(shown(gpu, on_cpu, std::cref(pixels)) == unshaded);
}

TEST_CASE("a world's picture refuses the other backend's frames, and keeps its backend through a new size", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr PixelSize WIDER{.width = 20, .height = 12};
    const GPU gpu = make_gpu();
    WorldPicture picture = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    const IndexedSurface pixels = drawn_by_cpu(SIZE);
    CHECK_FALSE(shown(gpu, picture, std::cref(pixels)).has_value());
    CHECK(shown(gpu, picture, drawn_by_gpu()).has_value());

    // The same backend again changes nothing.
    REQUIRE(picture.use(gpu.device, DrawBackend::SDL, "the test's world"));
    CHECK(picture.backend() == DrawBackend::SDL);

    REQUIRE(picture.use(gpu.device, DrawBackend::CPU, "the test's world"));
    CHECK_FALSE(shown(gpu, picture, drawn_by_gpu()).has_value());
    CHECK(picture.fit(gpu.device, WIDER, "the test's world"));
    CHECK(picture.backend() == DrawBackend::CPU);
    CHECK(picture.width() == WIDER.width);
    const IndexedSurface wider = drawn_by_cpu(WIDER);
    CHECK(shown(gpu, picture, std::cref(wider)).has_value());
    // A frame of the size the picture had is refused too.
    CHECK_FALSE(shown(gpu, picture, std::cref(pixels)).has_value());

    REQUIRE(picture.use(gpu.device, DrawBackend::SDL, "the test's world"));
    CHECK(picture.backend() == DrawBackend::SDL);
    CHECK(picture.width() == WIDER.width);
    CHECK(shown(gpu, picture, drawn_by_gpu()).has_value());

    // One made for the CPU takes its frames from the start.
    WorldPicture for_cpu = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::CPU));
    CHECK(for_cpu.backend() == DrawBackend::CPU);
    CHECK(shown(gpu, for_cpu, std::cref(pixels)).has_value());
    CHECK_FALSE(shown(gpu, for_cpu, drawn_by_gpu()).has_value());
}

TEST_CASE("a world's pictures switched together all take the backend, each at its own size", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr PixelSize WIDER{.width = 20, .height = 12};
    const GPU gpu = make_gpu();
    WorldPicture world = must(WorldPicture::create(gpu.device, FORMAT, SIZE, DrawBackend::SDL));
    WorldPicture hud = must(WorldPicture::create(gpu.device, FORMAT, WIDER, DrawBackend::SDL));
    REQUIRE(WorldPicture::use_all(gpu.device, DrawBackend::CPU, {&world, &hud}, "the test's world"));
    CHECK(world.backend() == DrawBackend::CPU);
    CHECK(hud.backend() == DrawBackend::CPU);
    CHECK(hud.width() == WIDER.width);
    const IndexedSurface pixels = drawn_by_cpu(SIZE);
    const IndexedSurface wider = drawn_by_cpu(WIDER);
    CHECK(shown(gpu, world, std::cref(pixels)).has_value());
    CHECK(shown(gpu, hud, std::cref(wider)).has_value());

    // One that already takes the backend's frames is left as it is.
    REQUIRE(world.use(gpu.device, DrawBackend::SDL, "the test's world"));
    REQUIRE(WorldPicture::use_all(gpu.device, DrawBackend::SDL, {&world, &hud}, "the test's world"));
    CHECK(world.backend() == DrawBackend::SDL);
    CHECK(hud.backend() == DrawBackend::SDL);
    CHECK(shown(gpu, world, drawn_by_gpu()).has_value());
    CHECK(shown(gpu, hud, drawn_by_gpu()).has_value());
}
