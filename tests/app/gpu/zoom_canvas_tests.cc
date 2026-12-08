// SPDX-License-Identifier: GPL-3.0-or-later
// The zoom's canvas grows to the largest size asked, and a crop of it shown
// over the screen is the canvas itself at the screen's size, or filtered
// between its pixels at any other, read back on every GPU driver the
// machine has. Without a GPU the tests skip.
#include <wh/gpu/gpu_renderer.hh>
#include <wh/gpu/presenter.hh>
#include <wh/gpu/zoom_canvas.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>
#include <wh/sdl/window/window.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <utility>
#include <vector>

using wh::gpu::GPURenderer;
using wh::gpu::Presenter;
using wh::gpu::zoom_canvas_size;
using wh::gpu::zoom_view;
using wh::gpu::ZoomCanvas;
using wh::gpu::ZoomView;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::renderer::ClipRect;
using wh::renderer::Palette;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Pixels;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::PixelSize;
using wh::sdl::SwapchainTexture;

namespace {

constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr PixelSize FULL_HD{.width = 1920, .height = 1080};
constexpr double SQRT_2 = 1.4142135623730951;
constexpr std::int32_t IMAGE_WIDTH = 7;
constexpr std::int32_t IMAGE_HEIGHT = 5;
// The image is drawn on the canvas this many times as large.
constexpr std::int32_t TIMES = 3;
constexpr std::int32_t CANVAS_WIDTH = IMAGE_WIDTH * TIMES;
constexpr std::int32_t CANVAS_HEIGHT = IMAGE_HEIGHT * TIMES;
constexpr PixelSize CANVAS_SIZE{.width = CANVAS_WIDTH, .height = CANVAS_HEIGHT};
constexpr std::int32_t CHANNELS = 4;
constexpr std::uint8_t SOLID = 255;
constexpr std::int32_t FIRST_INDEX = 10;
// A step of a colour channel the GPU's filtering may round to either way.
constexpr std::int32_t ROUNDING = 1;

Palette make_palette() {
    Palette palette{};
    for (std::size_t index = 0; index < palette.size(); ++index) {
        palette[index] = {.red = static_cast<std::uint8_t>(index * 5),
                          .green = static_cast<std::uint8_t>(SOLID - (index * 3)),
                          .blue = static_cast<std::uint8_t>(index * 11)};
    }

    return palette;
}

// The renderer's target with each pixel its own index.
GPURenderer drawn_image(const GPU& gpu) {
    GPURenderer renderer = must(GPURenderer::create(gpu.device, IMAGE_WIDTH, IMAGE_HEIGHT));
    Pixels run;
    for (std::int32_t y = 0; y < IMAGE_HEIGHT; ++y) {
        for (std::int32_t x = 0; x < IMAGE_WIDTH; ++x) {
            run.pixels.push_back(
                {.x = x, .y = y, .colour = static_cast<std::uint8_t>(FIRST_INDEX + (y * IMAGE_WIDTH) + x)});
        }
    }

    FrameOps frame;
    frame.ops.emplace_back(std::move(run));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame));
    must(commands.submit());
    return renderer;
}

// A canvas holding the image TIMES as large, nearest.
ZoomCanvas drawn_canvas(const GPU& gpu, SDL_GPUTextureFormat format) {
    const GPURenderer renderer = drawn_image(gpu);
    const Presenter presenter = must(Presenter::create(gpu.device, format));
    ZoomCanvas zoom = must(ZoomCanvas::create(gpu.device, format));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    const SwapchainTexture canvas = must(zoom.canvas(commands.get(), CANVAS_SIZE));
    must(presenter.draw(commands.get(), canvas, {.left = 0, .top = 0, .right = CANVAS_WIDTH, .bottom = CANVAS_HEIGHT},
                        renderer, make_palette()));
    must(commands.submit());
    return zoom;
}

bool same(const PixelSize& one, const PixelSize& other) {
    return one.width == other.width && one.height == other.height;
}

std::vector<std::uint8_t> read_canvas(const GPU& gpu, ZoomCanvas& zoom) {
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    const SwapchainTexture canvas = must(zoom.canvas(commands.get(), CANVAS_SIZE));
    must(commands.submit());
    return read_back(gpu, canvas.texture, CANVAS_WIDTH, CANVAS_HEIGHT, CHANNELS);
}

std::int32_t channel_at(const std::vector<std::uint8_t>& pixels, std::int32_t width, std::int32_t x, std::int32_t y,
                        std::int32_t channel) {
    const auto at = [](std::int32_t value) { return static_cast<std::size_t>(value); };
    return pixels.at((((at(y) * at(width)) + at(x)) * at(CHANNELS)) + at(channel));
}

// The first channel of the screen's pixels that isn't that of the canvas's
// at the crop's place, or "".
std::string first_difference(const std::vector<std::uint8_t>& shown, const std::vector<std::uint8_t>& canvas,
                             const ClipRect& crop, std::int32_t width, std::int32_t height) {
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            for (std::int32_t channel = 0; channel < CHANNELS; ++channel) {
                const std::int32_t value = channel_at(shown, width, x, y, channel);
                const std::int32_t expected = channel_at(canvas, CANVAS_WIDTH, x + crop.left, y + crop.top, channel);
                if (value != expected) {
                    return std::format("pixel ({}, {}) channel {}: shown {}, expected {}", x, y, channel, value,
                                       expected);
                }
            }
        }
    }

    return {};
}

// The screen's pixels and the two of the canvas's an axis each lies
// between: a channel of `shown` must be within the four canvas pixels'
// least and most, or the first that isn't, or "".
std::string first_outside(const std::vector<std::uint8_t>& shown, const std::vector<std::uint8_t>& canvas,
                          const ClipRect& crop, std::int32_t width, std::int32_t height) {
    const double across = static_cast<double>(crop.right - crop.left) / width;
    const double down = static_cast<double>(crop.bottom - crop.top) / height;
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            const double from_x = crop.left + ((x + 0.5) * across) - 0.5;
            const double from_y = crop.top + ((y + 0.5) * down) - 0.5;
            const auto left = std::clamp(static_cast<std::int32_t>(std::floor(from_x)), 0, CANVAS_WIDTH - 1);
            const auto top = std::clamp(static_cast<std::int32_t>(std::floor(from_y)), 0, CANVAS_HEIGHT - 1);
            const std::int32_t right = std::min(left + 1, CANVAS_WIDTH - 1);
            const std::int32_t bottom = std::min(top + 1, CANVAS_HEIGHT - 1);
            for (std::int32_t channel = 0; channel < CHANNELS; ++channel) {
                const auto at = [&](std::int32_t from_x_at, std::int32_t from_y_at) {
                    return channel_at(canvas, CANVAS_WIDTH, from_x_at, from_y_at, channel);
                };
                const std::int32_t least =
                    std::min({at(left, top), at(right, top), at(left, bottom), at(right, bottom)});
                const std::int32_t most =
                    std::max({at(left, top), at(right, top), at(left, bottom), at(right, bottom)});
                const std::int32_t value = channel_at(shown, width, x, y, channel);
                if (value < least - ROUNDING || value > most + ROUNDING) {
                    return std::format("pixel ({}, {}) channel {}: shown {}, between {} and {}", x, y, channel, value,
                                       least, most);
                }
            }
        }
    }

    return {};
}

}  // namespace

TEST_CASE("a zoom's canvas is the size asked, made again cleared when asked another", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr PixelSize OTHER{.width = 6, .height = 4};
    const GPU gpu = make_gpu();
    ZoomCanvas zoom = drawn_canvas(gpu, FORMAT);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    const SwapchainTexture kept = must(zoom.canvas(commands.get(), CANVAS_SIZE));
    CHECK(kept.width == static_cast<std::uint32_t>(CANVAS_WIDTH));
    CHECK(kept.height == static_cast<std::uint32_t>(CANVAS_HEIGHT));
    const SwapchainTexture other = must(zoom.canvas(commands.get(), OTHER));
    CHECK(other.width == static_cast<std::uint32_t>(OTHER.width));
    CHECK(other.height == static_cast<std::uint32_t>(OTHER.height));
    CHECK_FALSE(zoom.canvas(commands.get(), {.width = 0, .height = 3}).has_value());
    CHECK_FALSE(zoom.canvas(commands.get(), {.width = 3, .height = -1}).has_value());
    must(commands.submit());
    CHECK(read_back(gpu, other.texture, OTHER.width, OTHER.height, CHANNELS) ==
          std::vector<std::uint8_t>(static_cast<std::size_t>(OTHER.width * OTHER.height * CHANNELS), 0));

    // The canvas the size it was keeps what was drawn on it.
    ZoomCanvas drawn = drawn_canvas(gpu, FORMAT);
    const std::vector<std::uint8_t> pixels = read_canvas(gpu, drawn);
    CHECK(std::ranges::any_of(pixels, [](std::uint8_t channel) { return channel != 0; }));
    CHECK(read_canvas(gpu, drawn) == pixels);

    // Let go, it is made again.
    drawn.release();
    CHECK(std::ranges::all_of(read_canvas(gpu, drawn), [](std::uint8_t channel) { return channel == 0; }));
}

TEST_CASE("a crop of the screen's size shows the canvas's pixels as they are", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect CROP{.left = 4, .top = 2, .right = 19, .bottom = 13};
    constexpr std::int32_t WIDTH = CROP.right - CROP.left;
    constexpr std::int32_t HEIGHT = CROP.bottom - CROP.top;

    const std::string driver = GENERATE(from_range(drivers()));
    const SDL_GPUTextureFormat format =
        GENERATE(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    INFO("driver " << driver << ", format " << static_cast<int>(format));
    const GPU gpu = make_gpu(driver);
    ZoomCanvas zoom = drawn_canvas(gpu, format);
    const GPUTexture screen = target_texture(gpu, format, WIDTH, HEIGHT);

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    zoom.show(commands.get(), {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, CROP);
    must(commands.submit());

    const std::vector<std::uint8_t> canvas = read_canvas(gpu, zoom);
    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    CHECK(first_difference(shown, canvas, CROP, WIDTH, HEIGHT) == "");
}

TEST_CASE("a crop spread over a larger screen blends each pixel of it from the canvas's around", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // About half as large again, so the edges between the image's pixels
    // fall between the screen's.
    constexpr ClipRect CROP{.left = 2, .top = 1, .right = 17, .bottom = 12};
    constexpr std::int32_t WIDTH = 23;
    constexpr std::int32_t HEIGHT = 17;

    const std::string driver = GENERATE(from_range(drivers()));
    INFO("driver " << driver);
    const GPU gpu = make_gpu(driver);
    ZoomCanvas zoom = drawn_canvas(gpu, FORMAT);
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    zoom.show(commands.get(), {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, CROP);
    must(commands.submit());

    const std::vector<std::uint8_t> canvas = read_canvas(gpu, zoom);
    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    CHECK(first_outside(shown, canvas, CROP, WIDTH, HEIGHT) == "");

    // Some of the screen's pixels are of no colour the image has: it is
    // filtered, not the nearest pixel's.
    const auto blended = [&](std::int32_t x) {
        const auto colour = [&](const std::vector<std::uint8_t>& pixels, std::int32_t width, std::int32_t at_x,
                                std::int32_t at_y) {
            return std::vector<std::int32_t>{channel_at(pixels, width, at_x, at_y, 0),
                                             channel_at(pixels, width, at_x, at_y, 1),
                                             channel_at(pixels, width, at_x, at_y, 2)};
        };
        const std::vector<std::int32_t> here = colour(shown, WIDTH, x, HEIGHT / 2);
        for (std::int32_t y = 0; y < CANVAS_HEIGHT; ++y) {
            for (std::int32_t canvas_x = 0; canvas_x < CANVAS_WIDTH; ++canvas_x) {
                if (colour(canvas, CANVAS_WIDTH, canvas_x, y) == here) {
                    return false;
                }
            }
        }

        return true;
    };
    bool any = false;
    for (std::int32_t x = 0; x < WIDTH; ++x) {
        any = any || blended(x);
    }

    CHECK(any);
}

TEST_CASE("a crop without pixels, past the canvas, of no canvas or on no screen shows nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::int32_t WIDTH = 9;
    constexpr std::int32_t HEIGHT = 6;
    constexpr float BEFORE = 0.25F;
    constexpr ClipRect SOME{.left = 1, .top = 1, .right = 8, .bottom = 6};

    const GPU gpu = make_gpu();
    ZoomCanvas zoom = drawn_canvas(gpu, FORMAT);
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);
    const SwapchainTexture on_screen{.texture = screen.get(), .width = WIDTH, .height = HEIGHT};
    {
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(wh::sdl::begin_clear_pass(commands, on_screen, {.r = BEFORE, .g = BEFORE, .b = BEFORE, .a = BEFORE}));
        must(commands.submit());
    }

    const std::vector<std::uint8_t> before = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    zoom.show(commands.get(), on_screen, {.left = 3, .top = 3, .right = 3, .bottom = 5});
    zoom.show(commands.get(), on_screen,
              {.left = CANVAS_WIDTH, .top = 0, .right = CANVAS_WIDTH + 4, .bottom = CANVAS_HEIGHT});
    zoom.show(commands.get(), {}, SOME);
    zoom.release();
    zoom.show(commands.get(), on_screen, SOME);
    must(commands.submit());

    CHECK(read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS) == before);
}

TEST_CASE("a crop past the canvas's edge is cut to it", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Past the top left, cut to the canvas's first WIDTH by HEIGHT pixels.
    constexpr ClipRect PAST{.left = -5, .top = -3, .right = 10, .bottom = 7};
    constexpr std::int32_t WIDTH = 10;
    constexpr std::int32_t HEIGHT = 7;

    const GPU gpu = make_gpu();
    ZoomCanvas zoom = drawn_canvas(gpu, FORMAT);
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    zoom.show(commands.get(), {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, PAST);
    must(commands.submit());

    const std::vector<std::uint8_t> canvas = read_canvas(gpu, zoom);
    const std::vector<std::uint8_t> shown = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    CHECK(first_difference(shown, canvas, {.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT}, WIDTH, HEIGHT) ==
          "");
}

TEST_CASE("a view at 1 is the screen's picture once, cropped whole", "[app]") {
    for (const double scale : {1.0, 0.5, -1.0, std::numeric_limits<double>::quiet_NaN()}) {
        CAPTURE(scale);
        const ZoomView view = zoom_view(FULL_HD, scale);
        CHECK(same(view.picture, FULL_HD));
        CHECK(view.times == 1);
        CHECK(view.crop == ClipRect{.left = 0, .top = 0, .right = FULL_HD.width, .bottom = FULL_HD.height});
    }

    // A screen without pixels is shown as it is at any scale.
    const ZoomView none = zoom_view({.width = 0, .height = 0}, SQRT_2);
    CHECK(same(none.picture, PixelSize{.width = 0, .height = 0}));
    CHECK(none.times == 1);
}

TEST_CASE("a view between whole scales draws a picture as large as the next, cropped to the screen", "[app]") {
    const ZoomView view = zoom_view(FULL_HD, SQRT_2);
    // 1920 and 1080 over the scale, rounded up, with a spare pixel each side.
    CHECK(same(view.picture, PixelSize{.width = 1360, .height = 766}));
    CHECK(view.times == 2);
    // 2715 and 1527 of the 2720 by 1532 drawn, centred.
    CHECK(view.crop == ClipRect{.left = 2, .top = 2, .right = 2717, .bottom = 1529});
}

TEST_CASE("a view at a whole scale crops a part of the picture's the screen's size", "[app]") {
    const ZoomView view = zoom_view(FULL_HD, 2.0);
    CHECK(same(view.picture, PixelSize{.width = 962, .height = 542}));
    CHECK(view.times == 2);
    CHECK(view.crop == ClipRect{.left = 2, .top = 2, .right = 1922, .bottom = 1082});
}

TEST_CASE("every view's crop is inside what it draws, a pixel from its edges", "[app]") {
    // A zoom's quarter doublings up to eight times.
    constexpr std::int32_t NOTCHES = 12;
    constexpr double NOTCHES_A_DOUBLING = 4.0;

    const std::int32_t notch = GENERATE(range(1, NOTCHES + 1));
    const PixelSize screen =
        GENERATE(FULL_HD, PixelSize{.width = 2560, .height = 1440}, PixelSize{.width = 3840, .height = 2160},
                 PixelSize{.width = 333, .height = 217}, PixelSize{.width = 1, .height = 1});
    CAPTURE(notch, screen.width, screen.height);
    const double scale = std::exp2(notch / NOTCHES_A_DOUBLING);
    const ZoomView view = zoom_view(screen, scale);
    CHECK(view.times == static_cast<std::int32_t>(std::ceil(scale)));
    CHECK(view.crop.left >= 1);
    CHECK(view.crop.top >= 1);
    CHECK(view.crop.right <= (view.picture.width * view.times) - 1);
    CHECK(view.crop.bottom <= (view.picture.height * view.times) - 1);
    CHECK(std::abs((view.crop.right - view.crop.left) - (screen.width * view.times / scale)) <= 0.5);
    CHECK(std::abs((view.crop.bottom - view.crop.top) - (screen.height * view.times / scale)) <= 0.5);
    // Within the canvas made for the screen.
    const PixelSize canvas = zoom_canvas_size(screen, std::exp2(NOTCHES / NOTCHES_A_DOUBLING));
    CHECK(view.picture.width * view.times <= canvas.width);
    CHECK(view.picture.height * view.times <= canvas.height);
}

TEST_CASE("a screen's canvas is the most a view of it draws, just past each whole scale", "[app]") {
    // Just past 1, 2 and 3, the picture drawn twice, three and four times.
    const PixelSize canvas = zoom_canvas_size(FULL_HD, 4.0);
    CHECK(same(canvas, PixelSize{.width = (1920 + 2) * 2, .height = (1080 + 2) * 2}));
    const ZoomView past_one = zoom_view(FULL_HD, std::nextafter(1.0, 2.0));
    CHECK(past_one.picture.width * past_one.times == canvas.width);
    // A pixel's screen draws the most just past 3.
    CHECK(same(zoom_canvas_size({.width = 1, .height = 1}, 4.0), PixelSize{.width = 12, .height = 12}));
    // No zoom past 1 draws nothing.
    CHECK(same(zoom_canvas_size(FULL_HD, 1.0), PixelSize{.width = 0, .height = 0}));
}
