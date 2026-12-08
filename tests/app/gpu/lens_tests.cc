// SPDX-License-Identifier: GPL-3.0-or-later
// The lens shows a picture of the screen over the screen: larger, its middle
// larger again, its colours split, blurred, open at the middle and as much
// of it as is asked, read back on every GPU driver the machine has and
// compared with the same sums done here. Without a GPU the tests skip.
#include <wh/assets/pictures/rgb.hh>
#include <wh/gpu/cpu_picture.hh>
#include <wh/gpu/lens.hh>
#include <wh/gpu/presenter.hh>
#include <wh/gpu/screen_picture.hh>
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
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <functional>
#include <string>
#include <vector>

using wh::assets::Rgb;
using wh::gpu::CPUPicture;
using wh::gpu::Lens;
using wh::gpu::Presenter;
using wh::gpu::ScreenPicture;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::renderer::IndexedSurface;
using wh::renderer::Palette;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::SwapchainTexture;

namespace {

constexpr std::int32_t WIDTH = 16;
constexpr std::int32_t HEIGHT = 12;
constexpr std::int32_t CHANNELS = 4;
constexpr float UNIT = 255.0F;
constexpr float HALF = 0.5F;
// What the screen holds before the lens draws.
constexpr std::array<std::uint8_t, CHANNELS> BEFORE{200, 30, 90, 77};
// A GPU's own rounding, of the places it reads between pixels and of the
// colours it writes.
constexpr int ROUNDING = 2;

constexpr std::uint8_t WHITE = 255;
// One colour for a whole picture.
constexpr Rgb FLAT{.red = 40, .green = 160, .blue = 250};

// A colour's red, green and blue as bytes with their parts.
using Colour = std::array<float, 3>;

// The slopes: a picture whose red rises 8 a pixel to the right, whose green
// rises 10 a pixel down and whose blue falls 8 a pixel to the right, so a
// place between its pixels has the colour the slopes have there. `x` and
// `y` count pixels from the picture's left top corner.
constexpr float RED_ACROSS = 8.0F;
constexpr float GREEN_DOWN = 10.0F;

Colour slopes_at(float x, float y) { return {RED_ACROSS * x, GREEN_DOWN * y, UNIT - (RED_ACROSS * x)}; }

std::uint8_t byte_of(float channel) { return static_cast<std::uint8_t>(std::lround(std::clamp(channel, 0.0F, UNIT))); }

// The colour of the slopes' pixel (x, y), read at its middle.
Rgb slopes_pixel(std::int32_t x, std::int32_t y) {
    const Colour colour = slopes_at(static_cast<float>(x) + HALF, static_cast<float>(y) + HALF);
    return {.red = byte_of(colour[0]), .green = byte_of(colour[1]), .blue = byte_of(colour[2])};
}

// A finished picture `width` by `height` pixels whose pixel (x, y) is
// `colour_at(x, y)`: each pixel its own palette index, shown on the picture
// by the presenter. No more pixels than a palette has colours.
ScreenPicture drawn_picture(const GPU& gpu, SDL_GPUTextureFormat format, std::int32_t width, std::int32_t height,
                            const std::function<Rgb(std::int32_t, std::int32_t)>& colour_at) {
    Palette palette{};
    REQUIRE(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) <= palette.size());
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(width) * static_cast<std::size_t>(height), 0);
    IndexedSurface surface(width, height, width, bytes);
    for (std::int32_t y = 0; y < height; ++y) {
        for (std::int32_t x = 0; x < width; ++x) {
            const std::int32_t index = (y * width) + x;
            palette.at(static_cast<std::size_t>(index)) = colour_at(x, y);
            surface.put_pixel(x, y, index);
        }
    }

    ScreenPicture picture = must(ScreenPicture::create(gpu.device, format, width, height));
    CPUPicture indices = must(CPUPicture::create(gpu.device, width, height));
    const Presenter presenter = must(Presenter::create(gpu.device, format));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(indices.upload(commands.get(), surface));
    must(presenter.draw(commands.get(), picture.screen(), {.left = 0, .top = 0, .right = width, .bottom = height},
                        indices, palette));
    picture.finish(commands.get());
    must(commands.submit());
    return picture;
}

// A screen of `format` holding BEFORE.
GPUTexture make_screen(const GPU& gpu, SDL_GPUTextureFormat format) {
    GPUTexture screen = target_texture(gpu, format, WIDTH, HEIGHT);
    const auto channel = [](std::uint8_t value) { return static_cast<float>(value) / UNIT; };
    const SDL_FColor before{
        .r = channel(BEFORE[0]), .g = channel(BEFORE[1]), .b = channel(BEFORE[2]), .a = channel(BEFORE[3])};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, {.texture = screen.get(), .width = WIDTH, .height = HEIGHT}, before));
    must(commands.submit());
    return screen;
}

SwapchainTexture as_screen(const GPUTexture& texture) {
    return {.texture = texture.get(), .width = WIDTH, .height = HEIGHT};
}

// What the screen shows after `picture` is drawn on it through a lens of
// `shape`: red, green, blue and alpha a pixel, whatever order the format
// holds them in.
std::vector<std::array<std::uint8_t, CHANNELS>> shown_through(const GPU& gpu, SDL_GPUTextureFormat format,
                                                              const ScreenPicture& picture, const Lens::Shape& shape) {
    const Lens lens = must(Lens::create(gpu.device, format));
    const GPUTexture screen = make_screen(gpu, format);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(lens.draw(commands.get(), as_screen(screen), picture, shape));
    must(commands.submit());

    const std::vector<std::uint8_t> bytes = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    const bool blue_first = format == SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM;
    std::vector<std::array<std::uint8_t, CHANNELS>> pixels;
    for (std::size_t at = 0; at + CHANNELS <= bytes.size(); at += CHANNELS) {
        pixels.push_back(
            {bytes[at + (blue_first ? 2 : 0)], bytes[at + 1], bytes[at + (blue_first ? 0 : 2)], bytes[at + 3]});
    }

    return pixels;
}

// Where the screen's pixel lies from the screen's middle, and how far of
// the way to a corner.
struct Outward {
    float x = 0.0F;
    float y = 0.0F;
    float away = 0.0F;
};

Outward outward_of(std::int32_t x, std::int32_t y) {
    const float middle_x = static_cast<float>(WIDTH) * HALF;
    const float middle_y = static_cast<float>(HEIGHT) * HALF;
    const float from_x = (static_cast<float>(x) + HALF) - middle_x;
    const float from_y = (static_cast<float>(y) + HALF) - middle_y;
    return {
        .x = from_x, .y = from_y, .away = std::min(1.0F, std::hypot(from_x, from_y) / std::hypot(middle_x, middle_y))};
}

// The slopes' colour the screen's pixel (x, y) reads through `shape` at
// `zoom`, from a picture the screen's size.
Colour read_through(std::int32_t x, std::int32_t y, const Lens::Shape& shape, float zoom) {
    const Outward outward = outward_of(x, y);
    const float nearer = ((1.0F - shape.bulge) + (shape.bulge * outward.away * outward.away)) / zoom;
    return slopes_at((static_cast<float>(WIDTH) * HALF) + (outward.x * nearer),
                     (static_cast<float>(HEIGHT) * HALF) + (outward.y * nearer));
}

// How much of the picture shows at the screen's pixel (x, y).
float showing(std::int32_t x, std::int32_t y, const Lens::Shape& shape) {
    const float across = std::clamp((outward_of(x, y).away - (shape.opening - shape.rim)) / shape.rim, 0.0F, 1.0F);
    return across * across * (3.0F - (2.0F * across)) * shape.shown;
}

// The first pixel the screen shows otherwise than the slopes read through
// `shape` over BEFORE, or "". The screen keeps its alpha.
std::string first_difference(const std::vector<std::array<std::uint8_t, CHANNELS>>& shown, const Lens::Shape& shape) {
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            const Colour read{read_through(x, y, shape, shape.zoom * (1.0F - shape.split))[0],
                              read_through(x, y, shape, shape.zoom)[1],
                              read_through(x, y, shape, shape.zoom * (1.0F + shape.split))[2]};
            const float through = showing(x, y, shape);
            std::array<std::uint8_t, CHANNELS> expected{0, 0, 0, BEFORE[3]};
            for (std::size_t channel = 0; channel < read.size(); ++channel) {
                expected.at(channel) =
                    byte_of((read.at(channel) * through) + (static_cast<float>(BEFORE.at(channel)) * (1.0F - through)));
            }

            const auto& pixel = shown.at((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x));
            for (std::size_t channel = 0; channel < expected.size(); ++channel) {
                if (std::abs(pixel.at(channel) - expected.at(channel)) > ROUNDING) {
                    return std::format("pixel ({}, {}): shown {}, expected {}", x, y, pixel, expected);
                }
            }
        }
    }

    return "";
}

}  // namespace

TEST_CASE("a lens shows the picture as its shape says", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const std::vector<std::string> names = drivers();
    const std::string driver = GENERATE_COPY(from_range(names));
    const SDL_GPUTextureFormat format =
        GENERATE(SDL_GPU_TEXTUREFORMAT_B8G8R8A8_UNORM, SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM);
    CAPTURE(driver, format);
    const GPU gpu = make_gpu(driver);
    const ScreenPicture picture = drawn_picture(gpu, format, WIDTH, HEIGHT, slopes_pixel);

    SECTION("flat, whole and sharp, the picture as it is") {
        const auto shown = shown_through(gpu, format, picture, {});
        CHECK(first_difference(shown, {}) == "");
        // Each pixel reads its own, to the byte.
        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                const Rgb colour = slopes_pixel(x, y);
                const auto& pixel = shown.at((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x));
                CAPTURE(x, y);
                CHECK(pixel == std::array<std::uint8_t, CHANNELS>{colour.red, colour.green, colour.blue, BEFORE[3]});
            }
        }
    }

    SECTION("zoomed, every pixel reads nearer the middle") {
        const Lens::Shape shape{.zoom = 2.0F};
        CHECK(first_difference(shown_through(gpu, format, picture, shape), shape) == "");
    }

    SECTION("bulged, the middle reads nearer the middle than the corners do") {
        const Lens::Shape shape{.zoom = 1.25F, .bulge = 0.6F};
        CHECK(first_difference(shown_through(gpu, format, picture, shape), shape) == "");
    }

    SECTION("split, red reads smaller than green and blue larger") {
        const Lens::Shape shape{.zoom = 2.0F, .bulge = 0.3F, .split = 0.25F};
        CHECK(first_difference(shown_through(gpu, format, picture, shape), shape) == "");
    }

    SECTION("part shown, the screen shows through all over") {
        const Lens::Shape shape{.zoom = 1.5F, .shown = 0.4F};
        CHECK(first_difference(shown_through(gpu, format, picture, shape), shape) == "");
    }

    SECTION("not shown at all, the screen as it was") {
        const auto shown = shown_through(gpu, format, picture, {.zoom = 1.5F, .shown = 0.0F});
        CHECK(std::ranges::all_of(shown, [](const auto& pixel) { return pixel == BEFORE; }));
    }

    SECTION("open at the middle, the screen shows there and the picture past the rim") {
        const Lens::Shape shape{.zoom = 1.5F, .bulge = 0.5F, .opening = 0.7F, .rim = 0.4F};
        const auto shown = shown_through(gpu, format, picture, shape);
        CHECK(first_difference(shown, shape) == "");
        // The middle is the screen's own, and a corner the picture's.
        CHECK(shown.at((static_cast<std::size_t>(HEIGHT / 2) * WIDTH) + (WIDTH / 2)) == BEFORE);
        CHECK(showing(0, 0, shape) == 1.0F);
    }

    SECTION("open past the corners, the screen as it was") {
        const auto shown = shown_through(gpu, format, picture, {.zoom = 1.5F, .opening = 1.5F, .rim = 0.45F});
        CHECK(std::ranges::all_of(shown, [](const auto& pixel) { return pixel == BEFORE; }));
    }

    SECTION("an opening without a rim has a hard edge") {
        const Lens::Shape shape{.zoom = 1.5F, .opening = 0.5F, .rim = 0.0F};
        const auto shown = shown_through(gpu, format, picture, shape);
        CHECK(shown.at((static_cast<std::size_t>(HEIGHT / 2) * WIDTH) + (WIDTH / 2)) == BEFORE);
        const Colour corner = read_through(0, 0, shape, shape.zoom);
        CHECK(std::abs(shown.front()[0] - byte_of(corner[0])) <= ROUNDING);
        CHECK(std::abs(shown.front()[1] - byte_of(corner[1])) <= ROUNDING);
    }
}

TEST_CASE("a lens stretches a picture of another size over the screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const std::vector<std::string> names = drivers();
    const std::string driver = GENERATE_COPY(from_range(names));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    // Half the screen's size each way: a pixel of the screen reads half as
    // far along the slopes.
    const ScreenPicture picture = drawn_picture(gpu, FORMAT, WIDTH / 2, HEIGHT / 2, slopes_pixel);
    const auto shown = shown_through(gpu, FORMAT, picture, {});
    // Past the middles of the picture's outermost pixels there is no slope
    // to read between, so the screen's outermost pixels are left out.
    for (std::int32_t y = 1; y < HEIGHT - 1; ++y) {
        for (std::int32_t x = 1; x < WIDTH - 1; ++x) {
            const Colour colour =
                slopes_at((static_cast<float>(x) + HALF) * HALF, (static_cast<float>(y) + HALF) * HALF);
            const auto& pixel = shown.at((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x));
            CAPTURE(x, y, pixel);
            CHECK(std::abs(pixel[0] - byte_of(colour[0])) <= ROUNDING);
            CHECK(std::abs(pixel[1] - byte_of(colour[1])) <= ROUNDING);
            CHECK(std::abs(pixel[2] - byte_of(colour[2])) <= ROUNDING);
        }
    }
}

TEST_CASE("a lens blurs the picture", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const std::vector<std::string> names = drivers();
    const std::string driver = GENERATE_COPY(from_range(names));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    // A blur one pixel in radius.
    const Lens::Shape blurred{.blur = 1.0F / static_cast<float>(HEIGHT)};

    SECTION("an edge spreads to both sides and no further than the blur reaches") {
        // Black on the left half, white on the right.
        const ScreenPicture picture = drawn_picture(gpu, FORMAT, WIDTH, HEIGHT, [](std::int32_t x, std::int32_t) {
            const std::uint8_t shade = x < WIDTH / 2 ? std::uint8_t{0} : WHITE;
            return Rgb{.red = shade, .green = shade, .blue = shade};
        });
        const auto shown = shown_through(gpu, FORMAT, picture, blurred);
        // A row away from the top and the bottom, where every row reads the same.
        const std::size_t row = static_cast<std::size_t>(HEIGHT / 2) * WIDTH;
        // The blur reads two of its radii out: three pixels from the edge,
        // nothing of the other side.
        CHECK(shown.at(row + (WIDTH / 2) - 3)[0] == 0);
        CHECK(shown.at(row + (WIDTH / 2) + 2)[0] == WHITE);
        const int left_of_edge = shown.at(row + (WIDTH / 2) - 1)[0];
        const int right_of_edge = shown.at(row + (WIDTH / 2))[0];
        CHECK(left_of_edge > 0);
        CHECK(left_of_edge < right_of_edge);
        CHECK(right_of_edge < WHITE);
        // As much white came over the edge as black went the other way.
        CHECK(std::abs((left_of_edge + right_of_edge) - WHITE) <= 2 * ROUNDING);
        for (std::size_t x = 1; x < WIDTH; ++x) {
            CAPTURE(x);
            CHECK(shown.at(row + x)[0] >= shown.at(row + x - 1)[0]);
        }
    }

    SECTION("one colour all over stays that colour") {
        const ScreenPicture picture =
            drawn_picture(gpu, FORMAT, WIDTH, HEIGHT, [](std::int32_t, std::int32_t) { return FLAT; });
        const auto shown = shown_through(gpu, FORMAT, picture, {.blur = 0.5F});
        for (const auto& pixel : shown) {
            CAPTURE(pixel);
            CHECK(std::abs(pixel[0] - FLAT.red) <= ROUNDING);
            CHECK(std::abs(pixel[1] - FLAT.green) <= ROUNDING);
            CHECK(std::abs(pixel[2] - FLAT.blue) <= ROUNDING);
        }
    }
}

TEST_CASE("a lens draws nothing on a minimised window's screen", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const GPU gpu = make_gpu();
    constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    const ScreenPicture picture = drawn_picture(gpu, FORMAT, WIDTH, HEIGHT, slopes_pixel);
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    CHECK(lens.draw(commands.get(), {}, picture, {}));
    must(commands.submit());
}

TEST_CASE("a lens is refused for a screen no pass draws on", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const GPU gpu = make_gpu();
    const auto lens = Lens::create(gpu.device, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM);
    REQUIRE_FALSE(lens);
    CHECK(lens.error() == "the GPU cannot draw into the screen's format");
}
