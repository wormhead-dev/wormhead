// SPDX-License-Identifier: GPL-3.0-or-later
// The presenter shows the renderer's target, resolved with its drop shadow
// and bloom, or a CPU picture's directly through the palette: each pixel of
// the placed rectangle, and the rest of the screen as it was, with the
// pixels under a clear index left as they were, read back on every GPU driver
// the machine has. Without a GPU the tests skip.
#include <wh/assets/pictures/rgb.hh>
#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/renderer/gpu/bloom.hh>
#include <wh/renderer/gpu/effects.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using wh::gpu::CPUPicture;
using wh::gpu::GPURenderer;
using wh::gpu::Presenter;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::renderer::RgbaImage;
using wh::renderer::gpu::Bloom;
using wh::renderer::gpu::casts_shadow;
using wh::renderer::gpu::DropShadow;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::renderer::gpu::LayerPlanes;
using wh::renderer::gpu::Pixel;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::resolved;
using wh::renderer::gpu::shadow_falls_on;
using wh::renderer::gpu::Style;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::SwapchainTexture;

namespace {

constexpr std::int32_t IMAGE_WIDTH = 7;
constexpr std::int32_t IMAGE_HEIGHT = 5;
constexpr std::int32_t SCREEN_WIDTH = 23;
constexpr std::int32_t SCREEN_HEIGHT = 17;
constexpr std::int32_t CHANNELS = 4;
constexpr std::uint8_t SOLID = 255;
// The image's first index; each pixel has its own.
constexpr std::int32_t FIRST_INDEX = 10;
// What the screen holds before: red, green, blue and alpha no palette
// colour has.
constexpr std::array<std::uint8_t, CHANNELS> BEFORE{1, 2, 3, 4};
constexpr float UNIT = 255.0F;
// A colour's 256ths.
constexpr std::uint32_t WHOLE_COLOUR = 256;

Palette make_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {.red = static_cast<std::uint8_t>(index),
                          .green = static_cast<std::uint8_t>(SOLID - index),
                          .blue = static_cast<std::uint8_t>(index * 7)};
    }

    return palette;
}

std::int32_t index_at(std::int32_t x, std::int32_t y) { return FIRST_INDEX + (y * IMAGE_WIDTH) + x; }

// The renderer's target with each pixel its own index.
GPURenderer drawn_image(const GPU& gpu) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    Pixels run;
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            run.pixels.push_back({.x = x, .y = y, .colour = static_cast<std::uint8_t>(index_at(x, y))});
        }
    }

    FrameOps frame;
    frame.ops.emplace_back(std::move(run));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame));
    must(commands.submit());
    return renderer;
}

// The same image drawn by the CPU, on a surface whose rows are longer than
// the image, and uploaded.
CPUPicture uploaded_image(const GPU& gpu) {
    constexpr std::int32_t STRIDE = IMAGE_WIDTH + 3;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(STRIDE) * IMAGE_HEIGHT, 0);
    IndexedSurface surface(IMAGE_WIDTH, IMAGE_HEIGHT, STRIDE, bytes);
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            surface.put_pixel(x, y, index_at(x, y));
        }
    }

    CPUPicture picture = must(CPUPicture::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(picture.upload(commands.get(), surface));
    must(commands.submit());
    return picture;
}

// The layer each pixel of the shadowed image is drawn by: the land and a
// thing cast, the water and what is in front cover the background, the
// rest is background.
Layer layer_at(std::int32_t x, std::int32_t y) {
    struct Placed {
        std::int32_t x = 0;
        std::int32_t y = 0;
        Layer layer = Layer::BACK;
    };

    // (1, 1) shades the water at (3, 3), (2, 1) and (4, 0) shade the
    // background, (5, 2) casts past the image, and the front pixel and the
    // HUD cast nothing.
    constexpr std::array<Placed, 7> PLACED{{{.x = 1, .y = 1, .layer = Layer::LAND},
                                            {.x = 2, .y = 1, .layer = Layer::LAND},
                                            {.x = 4, .y = 0, .layer = Layer::OBJECT},
                                            {.x = 5, .y = 2, .layer = Layer::LAND},
                                            {.x = 3, .y = 3, .layer = Layer::WATER},
                                            {.x = 0, .y = 0, .layer = Layer::FRONT},
                                            {.x = 6, .y = 0, .layer = Layer::HUD}}};
    for (const Placed& placed : PLACED) {
        if (placed.x == x && placed.y == y) {
            return placed.layer;
        }
    }

    return Layer::BACK;
}

// The renderer's target with each pixel its own index, drawn by the layers
// layer_at says: the background first, then each other pixel again by its
// own layer.
GPURenderer drawn_shadowed_image(const GPU& gpu) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    FrameOps frame;
    std::vector<LayerMark> marks;
    Pixels background;
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            const Pixel pixel{.x = x, .y = y, .colour = static_cast<std::uint8_t>(index_at(x, y))};
            background.pixels.push_back(pixel);
            if (layer_at(x, y) != Layer::BACK) {
                marks.push_back({.first_op = frame.ops.size() + 1, .layer = layer_at(x, y)});
                frame.ops.emplace_back(Pixels{.pixels = {pixel}});
            }
        }
    }

    frame.ops.insert(frame.ops.begin(), std::move(background));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, marks));
    must(commands.submit());
    return renderer;
}

// Whether the shadow falls on the image's pixel (x, y).
bool shaded(std::int32_t x, std::int32_t y, const DropShadow& shadow) {
    const std::int32_t from_x = x - shadow.right;
    const std::int32_t from_y = y - shadow.down;
    return shadow_falls_on(layer_at(x, y)) && from_x >= 0 && from_x < IMAGE_WIDTH && from_y >= 0 &&
           from_y < IMAGE_HEIGHT && casts_shadow(layer_at(from_x, from_y));
}

// A screen of `format` holding BEFORE.
GPUTexture make_screen(const GPU& gpu, SDL_GPUTextureFormat format) {
    GPUTexture screen = target_texture(gpu, format, SCREEN_WIDTH, SCREEN_HEIGHT);

    const auto channel = [](std::uint8_t value) { return static_cast<float>(value) / UNIT; };
    const SDL_FColor before{
        .r = channel(BEFORE[0]), .g = channel(BEFORE[1]), .b = channel(BEFORE[2]), .a = channel(BEFORE[3])};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, {.texture = screen.get(), .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT},
                                   before));
    must(commands.submit());
    return screen;
}

SwapchainTexture as_screen(const GPUTexture& texture) {
    return {.texture = texture.get(), .width = SCREEN_WIDTH, .height = SCREEN_HEIGHT};
}

// What the screen should hold, red, green, blue and alpha a pixel. With a
// `clear` index, what it held before under that index, and its alpha before
// under the others. With a `shadow`, the shadowed image's pixels it falls on
// keep its part of their colour.
std::vector<std::array<std::uint8_t, CHANNELS>> expected_screen(const ClipRect& place, const Palette& palette,
                                                                std::optional<std::int32_t> clear = std::nullopt,
                                                                std::optional<DropShadow> shadow = std::nullopt) {
    std::vector<std::array<std::uint8_t, CHANNELS>> pixels;
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            if (x < place.left || x >= place.right || y < place.top || y >= place.bottom) {
                pixels.push_back(BEFORE);
                continue;
            }

            const std::int32_t image_x = ((x - place.left) * IMAGE_WIDTH) / (place.right - place.left);
            const std::int32_t image_y = ((y - place.top) * IMAGE_HEIGHT) / (place.bottom - place.top);
            const std::int32_t index = index_at(image_x, image_y);
            if (index == clear) {
                pixels.push_back(BEFORE);
                continue;
            }

            const auto& colour = palette.at(static_cast<std::size_t>(index));
            const std::uint32_t kept =
                shadow && shaded(image_x, image_y, *shadow) ? std::min(shadow->kept, WHOLE_COLOUR) : WHOLE_COLOUR;
            const auto part = [&](std::uint8_t channel) {
                return static_cast<std::uint8_t>((channel * kept) / WHOLE_COLOUR);
            };
            pixels.push_back({part(colour.red), part(colour.green), part(colour.blue), clear ? BEFORE[3] : SOLID});
        }
    }

    return pixels;
}

// What the screen should hold for the integer game image `image` shown over
// `place`, red, green, blue and alpha a pixel. The world picture is opaque;
// outside the place the screen keeps BEFORE.
std::vector<std::array<std::uint8_t, CHANNELS>> expected_resolved_screen(const RgbaImage& image,
                                                                         const ClipRect& place) {
    std::vector<std::array<std::uint8_t, CHANNELS>> pixels;
    for (std::int32_t y = 0; y < SCREEN_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < SCREEN_WIDTH; ++x) {
            if (x < place.left || x >= place.right || y < place.top || y >= place.bottom) {
                pixels.push_back(BEFORE);
                continue;
            }

            const std::int32_t image_x = ((x - place.left) * image.width) / (place.right - place.left);
            const std::int32_t image_y = ((y - place.top) * image.height) / (place.bottom - place.top);
            const std::size_t at = (static_cast<std::size_t>((image_y * image.width) + image_x) * CHANNELS);
            pixels.push_back({image.pixels.at(at), image.pixels.at(at + 1), image.pixels.at(at + 2), SOLID});
        }
    }

    return pixels;
}

// The first pixel the screen shows otherwise than expected, or "". A BGRA
// screen holds blue first.
std::string first_difference(const std::vector<std::uint8_t>& shown,
                             const std::vector<std::array<std::uint8_t, CHANNELS>>& expected,
                             SDL_GPUTextureFormat format) {
    const bool blue_first = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    for (std::size_t pixel = 0; pixel < expected.size(); ++pixel) {
        const std::size_t at = pixel * CHANNELS;
        const std::array<std::uint8_t, CHANNELS> rgba{shown.at(at + (blue_first ? 2 : 0)), shown.at(at + 1),
                                                      shown.at(at + (blue_first ? 0 : 2)), shown.at(at + 3)};
        if (rgba != expected[pixel]) {
            const std::size_t width = SCREEN_WIDTH;
            return std::format("pixel ({}, {}): shown {}, expected {}", pixel % width, pixel / width, rgba,
                               expected[pixel]);
        }
    }

    return {};
}

// The swapchain's usual formats.
constexpr std::array<SDL_GPUTextureFormat, 2> FORMATS{SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM,
                                                      SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM};

// Twice the image's size, and a size no whole number scales to.
constexpr std::array<ClipRect, 2> PLACES{ClipRect{.left = 3, .top = 2, .right = 17, .bottom = 12},
                                         ClipRect{.left = 1, .top = 1, .right = 11, .bottom = 8}};

// What a fresh screen of `format` shows once `draw` has drawn on it.
template <typename Draw>
std::vector<std::uint8_t> presented(const GPU& gpu, SDL_GPUTextureFormat format, const Draw& draw) {
    const GPUTexture screen = make_screen(gpu, format);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(draw(commands.get(), as_screen(screen)));
    must(commands.submit());
    return read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
}

}  // namespace

// Each test makes one device a driver and goes through its cases on it: a
// device a case is slow to make.

TEST_CASE("the presenter shows the target through the palette over its place", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        const Presenter presenter = must(Presenter::create(gpu.device, format));
        // The places of PLACES, the whole screen, and past the screen's top
        // left.
        for (const ClipRect& place :
             {PLACES[0], PLACES[1], ClipRect{.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT},
              ClipRect{.left = -3, .top = -2, .right = 9, .bottom = 6}}) {
            INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                           << place.right << ", " << place.bottom);
            const std::vector<std::uint8_t> shown =
                presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                    return presenter.draw(commands, screen, place, renderer, palette);
                });
            CHECK(first_difference(shown, expected_screen(place, palette), format) == "");
        }
    }
}

TEST_CASE("a presenter with a clear index leaves the screen as it was under that index", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // The image's first pixel, and one inside it.
        for (const std::int32_t clear : {index_at(0, 0), index_at(3, 2)}) {
            const Presenter presenter = must(Presenter::create(gpu.device, format, static_cast<std::uint8_t>(clear)));
            for (const ClipRect& place : PLACES) {
                INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                               << place.right << ", " << place.bottom << ", clear " << clear);
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, place, renderer, palette);
                    });
                CHECK(first_difference(shown, expected_screen(place, palette, clear), format) == "");
            }
        }
    }
}

TEST_CASE("the presenter shows a CPU picture as it shows the renderer's target", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const CPUPicture picture = uploaded_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // Without a clear index, and with one inside the image.
        for (const std::optional<std::int32_t> clear : {std::optional<std::int32_t>{}, std::optional(index_at(3, 2))}) {
            const std::optional<std::uint8_t> clear_index =
                clear ? std::optional<std::uint8_t>(static_cast<std::uint8_t>(*clear)) : std::nullopt;
            const Presenter presenter = must(Presenter::create(gpu.device, format, clear_index));
            for (const ClipRect& place : PLACES) {
                INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                               << place.right << ", " << place.bottom << ", clear " << clear.value_or(-1));
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, place, picture, palette);
                    });
                CHECK(first_difference(shown, expected_screen(place, palette, clear), format) == "");
            }
        }
    }
}

TEST_CASE("a place without pixels or a screen without a texture shows nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    constexpr ClipRect EMPTY{.left = 5, .top = 5, .right = 5, .bottom = 9};
    constexpr ClipRect SOME{.left = 2, .top = 2, .right = 9, .bottom = 7};

    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_image(gpu);
    const Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    const GPUTexture screen = make_screen(gpu, FORMAT);
    const Palette palette = make_palette();

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(commands.get(), as_screen(screen), EMPTY, renderer, palette));
    must(presenter.draw(commands.get(), {}, SOME, renderer, palette));
    must(commands.submit());

    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
    CHECK(first_difference(shown, expected_screen({}, palette), FORMAT) == "");
}

TEST_CASE("a screen format that shows other colours than the palette's makes no presenter", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // sRGB, HDR10 and HDR swapchains', and a compressed one no GPU draws
    // into. (SDL's debug build asserts on SDL_GPU_TEXTUREFORMAT_INVALID
    // instead of refusing it.)
    const SDL_GPUTextureFormat format =
        GENERATE(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM_SRGB, SDL_GPU_TEXTUREFORMAT_R10G10B10A2_UNORM,
                 SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM);
    const GPU gpu = make_gpu();
    CHECK_FALSE(Presenter::create(gpu.device, format).has_value());
}

TEST_CASE("with the drop shadow, the background the land and the things cast on keeps part of its colour", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    // The usual shadow, others, and one that keeps more than the whole
    // colour, which keeps the whole.
    constexpr std::array<DropShadow, 4> SHADOWS{DropShadow{}, DropShadow{.right = 1, .down = 0, .kept = 200},
                                                DropShadow{.right = -1, .down = 1, .kept = 64},
                                                DropShadow{.right = 2, .down = 2, .kept = 300}};

    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    const Palette palette = make_palette();
    for (const SDL_GPUTextureFormat format : FORMATS) {
        // No clear index, and that of a shaded pixel: the screen shows
        // through it as it was, unshaded.
        for (const std::optional<std::int32_t> clear : {std::optional<std::int32_t>{}, std::optional(index_at(4, 3))}) {
            const Presenter presenter = must(Presenter::create(
                gpu.device, format, clear ? std::optional(static_cast<std::uint8_t>(*clear)) : std::nullopt));
            for (const DropShadow& shadow : SHADOWS) {
                INFO("format " << static_cast<int>(format) << ", shadow " << shadow.right << ", " << shadow.down << ", "
                               << shadow.kept << ", clear " << clear.value_or(-1));
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, PLACE, renderer, palette, Style{.drop_shadow = shadow});
                    });
                CHECK(first_difference(shown, expected_screen(PLACE, palette, clear, shadow), format) == "");
            }
        }
    }
}

TEST_CASE("without the drop shadow, the land and the things shade nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect PLACE{.left = 3, .top = 2, .right = 17, .bottom = 12};
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;

    const GPU gpu = make_gpu();
    const GPURenderer renderer = drawn_shadowed_image(gpu);
    const Presenter presenter = must(Presenter::create(gpu.device, FORMAT));
    const GPUTexture screen = make_screen(gpu, FORMAT);
    const Palette palette = make_palette();

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(presenter.draw(commands.get(), as_screen(screen), PLACE, renderer, palette));
    must(commands.submit());

    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), SCREEN_WIDTH, SCREEN_HEIGHT, CHANNELS);
    CHECK(first_difference(shown, expected_screen(PLACE, palette), FORMAT) == "");
}

TEST_CASE("the presenter's full-colour resolve matches resolved() over every format and placement", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t SIDE = 5;
    constexpr DropShadow SHADOW{};
    constexpr std::array<ClipRect, 4> PLACES_TO_TEST{
        ClipRect{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE},
        ClipRect{.left = 2, .top = 1, .right = 20, .bottom = 14},
        ClipRect{.left = -2, .top = -1, .right = 9, .bottom = 7},
        ClipRect{.left = 0, .top = 0, .right = SCREEN_WIDTH, .bottom = SCREEN_HEIGHT},
    };
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = make_palette();
    const GPURenderer renderer = [&] {
        GPURenderer made = must(GPURenderer::create(gpu.device, SIDE, SIDE));
        FrameOps frame;
        Fill fill;
        fill.area = ClipRect{.left = 0, .top = 0, .right = SIDE, .bottom = SIDE};
        fill.colour = 1;
        frame.ops.emplace_back(fill);
        Pixels readable;
        readable.pixels.push_back({.x = 1, .y = 1, .colour = 2});
        frame.ops.emplace_back(std::move(readable));
        Pixels wet;
        wet.pixels.push_back({.x = 3, .y = 3, .colour = 1});
        frame.ops.emplace_back(std::move(wet));
        const std::array<LayerMark, 2> marks{
            {{.first_op = 1, .layer = Layer::READABLE}, {.first_op = 2, .layer = Layer::WATER_SHADOW}}};
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(made.draw(commands.get(), frame, marks));
        must(commands.submit());
        return made;
    }();

    IndexedSurface target(SIDE, SIDE);
    LayerPlanes planes(SIDE, SIDE);
    for (std::int32_t y = 0; y < SIDE; ++y) {
        for (std::int32_t x = 0; x < SIDE; ++x) {
            target.put_pixel(x, y, 1);
            planes.wrote(x, y, Layer::BACK);
        }
    }

    target.put_pixel(1, 1, 2);
    planes.wrote(1, 1, Layer::READABLE);
    planes.wrote(3, 3, Layer::WATER_SHADOW);
    const RgbaImage image = resolved(target, planes, palette, Style{.drop_shadow = SHADOW});

    for (const SDL_GPUTextureFormat format : FORMATS) {
        const Presenter presenter = must(Presenter::create(gpu.device, format));
        for (const ClipRect& place : PLACES_TO_TEST) {
            INFO("format " << static_cast<int>(format) << ", place " << place.left << ", " << place.top << ", "
                           << place.right << ", " << place.bottom);
            const std::vector<std::uint8_t> shown =
                presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                    return presenter.draw(commands, screen, place, renderer, palette, Style{.drop_shadow = SHADOW});
                });
            CHECK(first_difference(shown, expected_resolved_screen(image, place), format) == "");
        }
    }
}

TEST_CASE("the presenter fits the game image and bloom grid again for a target of another size", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    constexpr Bloom LOOK{.threshold = 100, .cell = 2, .radius = 1, .strength = 256};
    constexpr Style STYLE{.bloom = LOOK};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    const Palette palette = make_palette();
    const Presenter presenter = must(Presenter::create(gpu.device, FORMAT));

    for (const std::int32_t side : {5, 11}) {
        const ClipRect place{.left = 0, .top = 0, .right = side, .bottom = side};
        const GPURenderer renderer = [&] {
            GPURenderer made = must(GPURenderer::create(gpu.device, side, side));
            FrameOps frame;
            Fill fill;
            fill.area = place;
            fill.colour = 1;
            frame.ops.emplace_back(fill);
            Pixels pixel;
            pixel.pixels.push_back({.x = 0, .y = 0, .colour = 2});
            frame.ops.emplace_back(std::move(pixel));
            CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
            must(made.draw(commands.get(), frame));
            must(commands.submit());
            return made;
        }();

        IndexedSurface target(side, side);
        LayerPlanes planes(side, side);
        for (std::int32_t y = 0; y < side; ++y) {
            for (std::int32_t x = 0; x < side; ++x) {
                target.put_pixel(x, y, x == 0 && y == 0 ? 2 : 1);
            }
        }

        const RgbaImage image = resolved(target, planes, palette, STYLE);
        const std::vector<std::uint8_t> shown =
            presented(gpu, FORMAT, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                return presenter.draw(commands, screen, place, renderer, palette, STYLE);
            });
        INFO("side " << side);
        CHECK(first_difference(shown, expected_resolved_screen(image, place), FORMAT) == "");
    }
}

TEST_CASE("the presenter's bloom matches resolved() byte for byte over random scenes, settings and limits", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 13;
    constexpr std::int32_t HEIGHT = 11;
    constexpr ClipRect PLACE{.left = 2, .top = 1, .right = 21, .bottom = 15};
    constexpr std::array<std::optional<Bloom>, 6> LOOKS{{
        std::nullopt,
        Bloom{},
        Bloom{.threshold = 0, .cell = 1, .radius = 0, .strength = 256},
        Bloom{.threshold = 254, .cell = 16, .radius = 16, .strength = 512},
        Bloom{.threshold = 128, .cell = 3, .radius = 2, .strength = 256},
        Bloom{.threshold = 999, .cell = 0, .radius = -4, .strength = 999},
    }};
    const std::string driver = GENERATE(from_range(drivers()));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {.red = static_cast<std::uint8_t>((index * 37) % 256),
                          .green = static_cast<std::uint8_t>((index * 91) % 256),
                          .blue = static_cast<std::uint8_t>((index * 53) % 256)};
    }

    palette[0] = {.red = 255, .green = 255, .blue = 255};
    palette[1] = {.red = 255, .green = 230, .blue = 180};
    palette[2] = {.red = 230, .green = 230, .blue = 230};
    palette[3] = {.red = 200, .green = 200, .blue = 200};
    palette[4] = {.red = 120, .green = 40, .blue = 20};
    palette[5] = {.red = 0, .green = 0, .blue = 0};
    palette[6] = {.red = 40, .green = 200, .blue = 120};
    palette[7] = {.red = 255, .green = 255, .blue = 0};
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));

    for (std::uint32_t seed = 1; seed <= 2; ++seed) {
        IndexedSurface target(WIDTH, HEIGHT);
        LayerPlanes planes(WIDTH, HEIGHT);
        std::array<std::vector<Pixel>, 8> by_layer;
        std::uint32_t state = (seed * 2654435761U) + 1U;
        const auto next = [&state] {
            state = (state * 1664525U) + 1013904223U;
            return state;
        };
        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                // Each layer has a white pixel on the first row.
                const auto layer = x < 8 && y == 0 ? static_cast<Layer>(x) : static_cast<Layer>(next() % 8U);
                const auto colour = x < 8 && y == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(next() % 8U);
                target.put_pixel(x, y, colour);
                planes.wrote(x, y, layer);
                by_layer.at(std::to_underlying(layer)).push_back({.x = x, .y = y, .colour = colour});
            }
        }

        FrameOps frame;
        std::vector<LayerMark> marks;
        for (std::size_t layer = 0; layer < by_layer.size(); ++layer) {
            if (by_layer.at(layer).empty()) {
                continue;
            }

            marks.push_back({.first_op = frame.ops.size(), .layer = static_cast<Layer>(layer)});
            frame.ops.emplace_back(Pixels{.pixels = std::move(by_layer.at(layer))});
        }

        CommandBuffer scene_commands = must(CommandBuffer::acquire(gpu.device));
        must(renderer.draw(scene_commands.get(), frame, marks));
        must(scene_commands.submit());

        for (const SDL_GPUTextureFormat format : FORMATS) {
            const Presenter presenter = must(Presenter::create(gpu.device, format));
            for (const std::optional<Bloom>& bloom : LOOKS) {
                const Style style{.drop_shadow = seed == 2 ? std::optional(DropShadow{}) : std::nullopt,
                                  .bloom = bloom};
                const RgbaImage image = resolved(target, planes, palette, style);
                if (!bloom) {
                    // The scenes have white world pixels: with bloom on the
                    // resolved picture differs, so this case proves the
                    // presenter does not bloom when bloom is off.
                    const RgbaImage default_bloom =
                        resolved(target, planes, palette, Style{.drop_shadow = style.drop_shadow, .bloom = Bloom{}});
                    INFO("seed " << seed << ", format " << static_cast<int>(format));
                    CHECK(default_bloom.pixels != image.pixels);
                }

                INFO("seed " << seed << ", format " << static_cast<int>(format) << ", bloom "
                             << (bloom ? "on" : "off"));
                if (bloom) {
                    INFO("bloom threshold " << bloom->threshold << ", cell " << bloom->cell << ", radius "
                                            << bloom->radius << ", strength " << bloom->strength);
                }
                const std::vector<std::uint8_t> shown =
                    presented(gpu, format, [&](SDL_GPUCommandBuffer* commands, const SwapchainTexture& screen) {
                        return presenter.draw(commands, screen, PLACE, renderer, palette, style);
                    });
                CHECK(first_difference(shown, expected_resolved_screen(image, PLACE), format) == "");
            }
        }
    }
}
