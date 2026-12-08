// SPDX-License-Identifier: GPL-3.0-or-later
// The ways into a match and out of it in the modern way: a screen's picture
// opens from its middle, swelling, blurring and parting its colours as it
// goes, until nothing of it shows, or closes in, from past the screen's
// corners, the same way back. The drawing is read back on the GPU SDL
// picks; without one those tests skip.
#include <screens/porthole.hh>

#include <wh/gpu/lens.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/gpu/gpu_objects.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <vector>

using wh::app::Porthole;
using wh::app::porthole_shape;
using wh::gpu::Lens;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::gpu::testing::target_texture;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::GPUTexture;
using wh::sdl::SwapchainTexture;

namespace {

constexpr std::int32_t WIDTH = 16;
constexpr std::int32_t HEIGHT = 12;
constexpr std::int32_t CHANNELS = 4;
constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::uint64_t SHOWN_MS = 5000;
constexpr float UNIT = 255.0F;
// The colour of the porthole's picture, and of the screen beneath it.
constexpr std::array<std::uint8_t, 3> PICTURE{40, 160, 250};
constexpr std::array<std::uint8_t, 3> BENEATH{200, 30, 90};
// A GPU's own rounding.
constexpr int ROUNDING = 2;

SDL_FColor colour_of(const std::array<std::uint8_t, 3>& rgb) {
    return {.r = static_cast<float>(rgb[0]) / UNIT,
            .g = static_cast<float>(rgb[1]) / UNIT,
            .b = static_cast<float>(rgb[2]) / UNIT,
            .a = 1.0F};
}

// A porthole going `way` whose picture is all one colour, shown through
// `lens`.
Porthole porthole_of(const GPU& gpu, const Lens& lens, Porthole::Way way) {
    Porthole porthole = must(Porthole::create(gpu.device, FORMAT, {.width = WIDTH, .height = HEIGHT}, lens, way));
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, porthole.picture(), colour_of(PICTURE)));
    porthole.finish_picture(commands.get());
    must(commands.submit());
    return porthole;
}

// The screen beneath with the porthole drawn over it at `now_ms`: red,
// green and blue a pixel.
std::vector<std::array<std::uint8_t, 3>> drawn_at(const GPU& gpu, const Porthole& porthole, std::uint64_t now_ms) {
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);
    const SwapchainTexture on_screen{.texture = screen.get(), .width = WIDTH, .height = HEIGHT};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, on_screen, colour_of(BENEATH)));
    must(porthole.draw(commands.get(), on_screen, now_ms));
    must(commands.submit());

    const std::vector<std::uint8_t> bytes = read_back(gpu, screen.get(), WIDTH, HEIGHT, CHANNELS);
    std::vector<std::array<std::uint8_t, 3>> pixels;
    for (std::size_t at = 0; at + CHANNELS <= bytes.size(); at += CHANNELS) {
        pixels.push_back({bytes[at], bytes[at + 1], bytes[at + 2]});
    }

    return pixels;
}

bool near(const std::array<std::uint8_t, 3>& pixel, const std::array<std::uint8_t, 3>& colour) {
    for (std::size_t channel = 0; channel < colour.size(); ++channel) {
        if (std::abs(pixel.at(channel) - colour.at(channel)) > ROUNDING) {
            return false;
        }
    }

    return true;
}

const std::array<std::uint8_t, 3>& pixel_at(const std::vector<std::array<std::uint8_t, 3>>& pixels, std::int32_t x,
                                            std::int32_t y) {
    return pixels.at((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x));
}

// Whether every pixel is near `colour`.
bool all(const std::vector<std::array<std::uint8_t, 3>>& pixels, const std::array<std::uint8_t, 3>& colour) {
    return std::ranges::all_of(pixels, [&colour](const auto& pixel) { return near(pixel, colour); });
}

}  // namespace

TEST_CASE("shut, the picture shows as it is, over the whole screen", "[app]") {
    const Lens::Shape start = porthole_shape(0.0F);
    CHECK(start.zoom == 1.0F);
    CHECK(start.bulge == 0.0F);
    CHECK(start.blur == 0.0F);
    CHECK(start.split == 0.0F);
    CHECK(start.shown == 1.0F);
    // Open nowhere: the rim's inner edge lies before the middle.
    CHECK(start.opening - start.rim < 0.0F);
    CHECK(start.opening <= 0.0F);
    // A part below 0, as 0.
    const Lens::Shape before = porthole_shape(-1.0F);
    CHECK(before.zoom == start.zoom);
    CHECK(before.opening == start.opening);
    CHECK(before.shown == start.shown);
}

TEST_CASE("open, nothing of the picture shows, opened past the screen's corners", "[app]") {
    const Lens::Shape end = porthole_shape(1.0F);
    CHECK(end.shown == 0.0F);
    // The rim's inner edge lies past the corners, 1 from the middle.
    CHECK(end.opening - end.rim > 1.0F);
    CHECK(end.zoom > 1.0F);
    CHECK(end.bulge > 0.0F);
    CHECK(end.blur > 0.0F);
    CHECK(end.split > 0.0F);
    // A part past 1, as 1.
    const Lens::Shape after = porthole_shape(2.0F);
    CHECK(after.shown == end.shown);
    CHECK(after.opening == end.opening);
    CHECK(after.zoom == end.zoom);
}

TEST_CASE("the farther open, the more the picture swells, blurs and parts its colours, and the less it shows",
          "[app]") {
    constexpr int STEPS = 20;
    Lens::Shape before = porthole_shape(0.0F);
    for (int step = 1; step <= STEPS; ++step) {
        const float part = static_cast<float>(step) / static_cast<float>(STEPS);
        CAPTURE(part);
        const Lens::Shape shape = porthole_shape(part);
        CHECK(shape.zoom > before.zoom);
        CHECK(shape.bulge > before.bulge);
        CHECK(shape.blur > before.blur);
        CHECK(shape.split > before.split);
        CHECK(shape.opening > before.opening);
        CHECK(shape.shown < before.shown);
        CHECK(shape.rim == before.rim);
        // A bulge of 1 or more would read from past the middle.
        CHECK(shape.bulge < 1.0F);
        before = shape;
    }
}

TEST_CASE("a picture that opens covers the screen beneath until it starts, then opens from its middle and goes",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    Porthole porthole = porthole_of(gpu, lens, Porthole::Way::OPENS);

    // Not started, whatever the time: the picture as it was.
    CHECK_FALSE(porthole.started());
    CHECK_FALSE(porthole.done(SHOWN_MS));
    CHECK(all(drawn_at(gpu, porthole, 0), PICTURE));
    CHECK(all(drawn_at(gpu, porthole, SHOWN_MS), PICTURE));

    porthole.start(SHOWN_MS);
    CHECK(porthole.started());
    CHECK(all(drawn_at(gpu, porthole, SHOWN_MS), PICTURE));
    CHECK_FALSE(porthole.done(SHOWN_MS));

    // Half way, the screen beneath shows at the middle and the picture still
    // near the corners.
    const auto half = drawn_at(gpu, porthole, SHOWN_MS + (Porthole::TAKES_MS / 2));
    CHECK(near(pixel_at(half, WIDTH / 2, HEIGHT / 2), BENEATH));
    CHECK_FALSE(near(pixel_at(half, 0, 0), BENEATH));
    CHECK_FALSE(porthole.done(SHOWN_MS + (Porthole::TAKES_MS / 2)));

    // Opened, only the screen beneath.
    const std::uint64_t opened_ms = SHOWN_MS + Porthole::TAKES_MS;
    CHECK(porthole.done(opened_ms));
    CHECK(all(drawn_at(gpu, porthole, opened_ms), BENEATH));
    CHECK(all(drawn_at(gpu, porthole, opened_ms + Porthole::TAKES_MS), BENEATH));
}

TEST_CASE("a picture that closes isn't there until it starts, then closes in from the corners over the whole screen",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    Porthole porthole = porthole_of(gpu, lens, Porthole::Way::CLOSES);

    // Not started, whatever the time: only the screen beneath.
    CHECK_FALSE(porthole.started());
    CHECK_FALSE(porthole.done(SHOWN_MS));
    CHECK(all(drawn_at(gpu, porthole, SHOWN_MS), BENEATH));

    porthole.start(SHOWN_MS);
    CHECK(all(drawn_at(gpu, porthole, SHOWN_MS), BENEATH));
    CHECK_FALSE(porthole.done(SHOWN_MS));

    // Half way, the picture shows near the corners and the screen beneath
    // still at the middle.
    const auto half = drawn_at(gpu, porthole, SHOWN_MS + (Porthole::TAKES_MS / 2));
    CHECK(near(pixel_at(half, WIDTH / 2, HEIGHT / 2), BENEATH));
    CHECK_FALSE(near(pixel_at(half, 0, 0), BENEATH));

    // Closed, only the picture, as it is.
    const std::uint64_t closed_ms = SHOWN_MS + Porthole::TAKES_MS;
    CHECK(porthole.done(closed_ms));
    CHECK(all(drawn_at(gpu, porthole, closed_ms), PICTURE));
    CHECK(all(drawn_at(gpu, porthole, closed_ms + Porthole::TAKES_MS), PICTURE));
}

TEST_CASE("a porthole is refused for a screen of no pixels", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    const auto porthole =
        Porthole::create(gpu.device, FORMAT, {.width = 0, .height = HEIGHT}, lens, Porthole::Way::OPENS);
    REQUIRE_FALSE(porthole);
    CHECK(porthole.error() == "a picture of the screen needs pixels");
    const auto unshown = Porthole::create(gpu.device, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, {.width = 8, .height = 8},
                                          lens, Porthole::Way::CLOSES);
    REQUIRE_FALSE(unshown);
    CHECK(unshown.error() == "the GPU cannot draw on the screen's format and read it too");
}
