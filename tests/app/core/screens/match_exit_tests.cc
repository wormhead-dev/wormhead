// SPDX-License-Identifier: GPL-3.0-or-later
// The way out of a match in the modern way: the match's last picture shows
// whole, and the menu closes in over it from the screen's corners until only
// the menu shows. The drawing is read back on the GPU SDL picks; without one
// those tests skip.
#include <screens/match_exit.hh>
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

using wh::app::MatchExit;
using wh::app::Porthole;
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
constexpr std::uint64_t LEFT_MS = 5000;
constexpr float UNIT = 255.0F;
// The match's colour and the menu's, and what the screen held before: none
// of it shows.
constexpr std::array<std::uint8_t, 3> MATCH{200, 30, 90};
constexpr std::array<std::uint8_t, 3> MENU{40, 160, 250};
constexpr std::array<std::uint8_t, 3> BEFORE{10, 250, 10};
// A GPU's own rounding.
constexpr int ROUNDING = 2;

SDL_FColor colour_of(const std::array<std::uint8_t, 3>& rgb) {
    return {.r = static_cast<float>(rgb[0]) / UNIT,
            .g = static_cast<float>(rgb[1]) / UNIT,
            .b = static_cast<float>(rgb[2]) / UNIT,
            .a = 1.0F};
}

// The screen with `exit` drawn on it at `now_ms`, the menu drawn on its
// picture first, as a frame does: red, green and blue a pixel.
std::vector<std::array<std::uint8_t, 3>> drawn_at(const GPU& gpu, const MatchExit& exit, std::uint64_t now_ms) {
    const GPUTexture screen = target_texture(gpu, FORMAT, WIDTH, HEIGHT);
    const SwapchainTexture on_screen{.texture = screen.get(), .width = WIDTH, .height = HEIGHT};
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, on_screen, colour_of(BEFORE)));
    must(wh::sdl::begin_clear_pass(commands, exit.menu_picture(), colour_of(MENU)));
    exit.finish_menu_picture(commands.get());
    must(exit.draw(commands.get(), on_screen, now_ms));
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

bool all(const std::vector<std::array<std::uint8_t, 3>>& pixels, const std::array<std::uint8_t, 3>& colour) {
    return std::ranges::all_of(pixels, [&colour](const auto& pixel) { return near(pixel, colour); });
}

const std::array<std::uint8_t, 3>& pixel_at(const std::vector<std::array<std::uint8_t, 3>>& pixels, std::int32_t x,
                                            std::int32_t y) {
    return pixels.at((static_cast<std::size_t>(y) * WIDTH) + static_cast<std::size_t>(x));
}

}  // namespace

TEST_CASE("the menu closes in over the match's last picture until only the menu shows", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    MatchExit exit = must(MatchExit::create(gpu.device, FORMAT, {.width = WIDTH, .height = HEIGHT}, lens));
    {
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        must(wh::sdl::begin_clear_pass(commands, exit.match_picture(), colour_of(MATCH)));
        exit.finish_match_picture(commands.get());
        must(commands.submit());
    }

    // Not started: the match's picture, whole.
    CHECK_FALSE(exit.started());
    CHECK(all(drawn_at(gpu, exit, LEFT_MS), MATCH));

    exit.start(LEFT_MS);
    CHECK(exit.started());
    CHECK(all(drawn_at(gpu, exit, LEFT_MS), MATCH));
    CHECK_FALSE(exit.closed(LEFT_MS));

    // Half way, the menu near the corners, the match still at the middle.
    const std::uint64_t half_ms = LEFT_MS + (Porthole::TAKES_MS / 2);
    const auto half = drawn_at(gpu, exit, half_ms);
    CHECK(near(pixel_at(half, WIDTH / 2, HEIGHT / 2), MATCH));
    CHECK_FALSE(near(pixel_at(half, 0, 0), MATCH));
    CHECK_FALSE(exit.closed(half_ms));

    // Closed, only the menu.
    const std::uint64_t closed_ms = LEFT_MS + Porthole::TAKES_MS;
    CHECK(exit.closed(closed_ms));
    CHECK(all(drawn_at(gpu, exit, closed_ms), MENU));
}

TEST_CASE("a way out is refused for a screen of no pixels, or of a format the GPU can't draw on", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const Lens lens = must(Lens::create(gpu.device, FORMAT));
    const auto none = MatchExit::create(gpu.device, FORMAT, {.width = 0, .height = HEIGHT}, lens);
    REQUIRE_FALSE(none);
    CHECK(none.error() == "a picture of the screen needs pixels");
    const auto unshown =
        MatchExit::create(gpu.device, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, {.width = 8, .height = 8}, lens);
    REQUIRE_FALSE(unshown);
    CHECK(unshown.error() == "the GPU cannot draw on the screen's format and read it too");
}
