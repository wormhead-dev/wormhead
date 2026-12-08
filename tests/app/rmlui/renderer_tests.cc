// SPDX-License-Identifier: GPL-3.0-or-later
// RmlUi's SDL_GPU renderer, with the multisampling
// cmake/patches/rmlui-sdl-gpu-msaa.patch gives it.
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>

#include <support/offscreen.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <RmlUi/Core/Types.h>
#include <RmlUi/Core/Vertex.h>
#include <RmlUi_Renderer_SDL_GPU.h>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <utility>

using wh::sdl::CommandBuffer;
using wh::sdl::create_gpu_device;
using wh::sdl::create_swapchain;
using wh::sdl::create_window;
using wh::sdl::gpu_available;
using wh::sdl::GpuDevice;
using wh::sdl::Swapchain;
using wh::sdl::SwapchainTexture;
using wh::sdl::Video;
using wh::sdl::Window;
using wh::sdl::WindowMode;
using wh::sdl::WindowState;
using wh::testing::Colour;
using wh::testing::draw_offscreen;
using wh::testing::Picture;

namespace {

constexpr std::uint32_t SIDE = 64;
constexpr SDL_FColor GREEN{.r = 0.0F, .g = 1.0F, .b = 0.0F, .a = 1.0F};
constexpr Colour GREEN_PIXEL{0, 255, 0, 255};
constexpr Colour WHITE_PIXEL{255, 255, 255, 255};

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// The renderer draws in the format of the window's swapchain.
struct Screen {
    Video video;
    Window window;
    GpuDevice device;
    Swapchain swapchain;
};

Screen hidden_screen() {
    Video video;
    Window window = must(create_window("wh-app-rmlui-tests", SIDE, SIDE, WindowState::NORMAL, WindowMode::WINDOWED));
    GpuDevice device = must(create_gpu_device());
    Swapchain swapchain = must(create_swapchain(device, window));
    return {.video = std::move(video),
            .window = std::move(window),
            .device = std::move(device),
            .swapchain = std::move(swapchain)};
}

// Whether the GPU has `samples` samples a pixel for the window's format.
bool has_samples(const Screen& screen, SDL_GPUSampleCount samples) {
    SDL_GPUDevice* device = screen.device.get();
    return SDL_GPUTextureSupportsSampleCount(device, SDL_GetGPUSwapchainTextureFormat(device, screen.window.get()),
                                             samples);
}

// A frame with a white triangle over the frame's top left half, its long edge
// slanting from the top right corner to the bottom left one.
void draw_triangle(RenderInterface_SDL_GPU& renderer, const CommandBuffer& buffer, const SwapchainTexture& frame) {
    renderer.BeginFrame(buffer.get(), frame.texture, frame.width, frame.height);

    const auto width = static_cast<float>(frame.width);
    const auto height = static_cast<float>(frame.height);
    const Rml::ColourbPremultiplied white(255, 255, 255, 255);
    const std::array vertices{Rml::Vertex{.position = {0.0F, 0.0F}, .colour = white, .tex_coord = {}},
                              Rml::Vertex{.position = {width, 0.0F}, .colour = white, .tex_coord = {}},
                              Rml::Vertex{.position = {0.0F, height}, .colour = white, .tex_coord = {}}};
    const std::array indices{0, 1, 2};
    const Rml::CompiledGeometryHandle triangle =
        renderer.CompileGeometry({vertices.data(), vertices.size()}, {indices.data(), indices.size()});
    renderer.RenderGeometry(triangle, {}, {});
    renderer.ReleaseGeometry(triangle);

    renderer.EndFrame();
}

// The pixels that are neither the triangle's white nor the frame's green.
auto between(const Picture& picture) {
    return std::ranges::count_if(picture.pixels,
                                 [](const Colour& pixel) { return pixel != WHITE_PIXEL && pixel != GREEN_PIXEL; });
}

}  // namespace

TEST_CASE("RmlUi's renderer draws a shape's edge hard at one sample a pixel and soft at four", "[renderer]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const auto [samples, soft] =
        GENERATE(table<SDL_GPUSampleCount, bool>({{SDL_GPU_SAMPLECOUNT_1, false}, {SDL_GPU_SAMPLECOUNT_4, true}}));
    const Screen screen = hidden_screen();
    if (!has_samples(screen, samples)) {
        SKIP("the GPU has no 4x for the window's format");
    }

    RenderInterface_SDL_GPU renderer(screen.device.get(), screen.window.get(), samples);
    REQUIRE(renderer.GetSampleCount() == samples);

    const Picture picture = draw_offscreen(
        screen.device, screen.window, SIDE, SIDE, GREEN,
        [&](const CommandBuffer& buffer, const SwapchainTexture& frame) { draw_triangle(renderer, buffer, frame); });
    // Away from the edge, the triangle, and the frame where nothing was drawn.
    CHECK(picture.at(4, 4) == WHITE_PIXEL);
    CHECK(picture.at(SIDE - 4, SIDE - 4) == GREEN_PIXEL);
    CHECK((between(picture) > 0) == soft);
    renderer.Shutdown();
}

TEST_CASE("RmlUi's renderer draws at four samples a pixel into frames of each size it's given", "[renderer]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const Screen screen = hidden_screen();
    if (!has_samples(screen, SDL_GPU_SAMPLECOUNT_4)) {
        SKIP("the GPU has no 4x for the window's format");
    }

    RenderInterface_SDL_GPU renderer(screen.device.get(), screen.window.get(), SDL_GPU_SAMPLECOUNT_4);
    REQUIRE(renderer.GetSampleCount() == SDL_GPU_SAMPLECOUNT_4);
    const auto draw = [&](const CommandBuffer& buffer, const SwapchainTexture& frame) {
        draw_triangle(renderer, buffer, frame);
    };

    const Picture square = draw_offscreen(screen.device, screen.window, SIDE, SIDE, GREEN, draw);
    CHECK(square.at(4, 4) == WHITE_PIXEL);

    // Wider than the first frame: the triangle reaches past where the first
    // frame ended.
    constexpr std::uint32_t WIDE = SIDE * 3 / 2;
    constexpr std::uint32_t LOW = SIDE / 2;
    const Picture wide = draw_offscreen(screen.device, screen.window, WIDE, LOW, GREEN, draw);
    CHECK(wide.at(WIDE - 8, 1) == WHITE_PIXEL);
    CHECK(wide.at(WIDE - 4, LOW - 4) == GREEN_PIXEL);
    CHECK(between(wide) > 0);
    renderer.Shutdown();
}
