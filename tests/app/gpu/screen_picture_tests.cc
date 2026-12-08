// SPDX-License-Identifier: GPL-3.0-or-later
// A picture of the screen stands in for the screen: a pass draws on it as on
// a window's texture, and it keeps what was drawn, read back on every GPU
// driver the machine has. Without a GPU the tests skip.
#include <wh/gpu/screen_picture.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <SDL3/SDL_gpu.h>
#include <SDL3/SDL_pixels.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

using wh::gpu::ScreenPicture;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;
using wh::sdl::SwapchainTexture;

namespace {

constexpr SDL_GPUTextureFormat FORMAT = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
constexpr std::int32_t CHANNELS = 4;
// A colour whose channels are all whole bytes.
constexpr SDL_FColor DRAWN{.r = 51.0F / 255.0F, .g = 102.0F / 255.0F, .b = 153.0F / 255.0F, .a = 1.0F};
constexpr std::uint8_t RED = 51;
constexpr std::uint8_t GREEN = 102;
constexpr std::uint8_t BLUE = 153;
constexpr std::uint8_t SOLID = 255;

}  // namespace

TEST_CASE("a picture of the screen keeps what a pass draws on it", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const std::vector<std::string> names = drivers();
    const std::string driver = GENERATE_COPY(from_range(names));
    CAPTURE(driver);
    const GPU gpu = make_gpu(driver);
    // A wide picture, a tall one, and one of a single pixel, which has no
    // smaller copy to make.
    const auto [width, height] =
        GENERATE(std::pair<std::int32_t, std::int32_t>{13, 6}, std::pair<std::int32_t, std::int32_t>{3, 9},
                 std::pair<std::int32_t, std::int32_t>{1, 1});
    CAPTURE(width, height);

    const ScreenPicture picture = must(ScreenPicture::create(gpu.device, FORMAT, width, height));
    CHECK(picture.width() == width);
    CHECK(picture.height() == height);
    const SwapchainTexture screen = picture.screen();
    REQUIRE(screen.texture == picture.texture());
    CHECK(screen.width == static_cast<std::uint32_t>(width));
    CHECK(screen.height == static_cast<std::uint32_t>(height));

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(wh::sdl::begin_clear_pass(commands, screen, DRAWN));
    picture.finish(commands.get());
    must(commands.submit());

    const std::vector<std::uint8_t> drawn = read_back(gpu, picture.texture(), width, height, CHANNELS);
    REQUIRE(drawn.size() == static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * CHANNELS);
    for (std::size_t at = 0; at < drawn.size(); at += CHANNELS) {
        CAPTURE(at);
        CHECK(drawn[at] == RED);
        CHECK(drawn[at + 1] == GREEN);
        CHECK(drawn[at + 2] == BLUE);
        CHECK(drawn[at + 3] == SOLID);
    }
}

TEST_CASE("a picture of the screen needs pixels", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const GPU gpu = make_gpu();
    const auto [width, height] =
        GENERATE(std::pair<std::int32_t, std::int32_t>{0, 4}, std::pair<std::int32_t, std::int32_t>{4, 0},
                 std::pair<std::int32_t, std::int32_t>{-1, 4});
    const auto picture = ScreenPicture::create(gpu.device, FORMAT, width, height);
    REQUIRE_FALSE(picture);
    CHECK(picture.error() == "a picture of the screen needs pixels");
}

TEST_CASE("a picture of the screen is refused in a format no pass draws on", "[app]") {
    if (!gpu_available()) {
        SKIP("no GPU on this machine");
    }

    const GPU gpu = make_gpu();
    // A compressed format is read, never drawn on.
    const auto picture = ScreenPicture::create(gpu.device, SDL_GPU_TEXTUREFORMAT_BC1_RGBA_UNORM, 8, 8);
    REQUIRE_FALSE(picture);
    CHECK(picture.error() == "the GPU cannot draw on the screen's format and read it too");
}
