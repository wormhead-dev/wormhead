// SPDX-License-Identifier: GPL-3.0-or-later
// A CPU picture is all 0, then holds what was uploaded last, the whole
// surface, read back on every GPU driver the machine has; a surface of
// another size is refused.
// Without a GPU the tests skip.
#include <wh/gpu/cpu_picture.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>

#include <support/gpu_support.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <cstdint>
#include <string>
#include <vector>

using wh::gpu::CPUPicture;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::gpu::testing::read_back;
using wh::renderer::IndexedSurface;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;

namespace {

constexpr std::int32_t WIDTH = 9;
constexpr std::int32_t HEIGHT = 6;

// A surface the picture's size, each pixel `first` on from its place.
IndexedSurface pattern(std::int32_t first) {
    IndexedSurface surface(WIDTH, HEIGHT);
    for (std::int32_t y = 0; y < HEIGHT; ++y) {
        for (std::int32_t x = 0; x < WIDTH; ++x) {
            surface.put_pixel(x, y, first + (y * WIDTH) + x);
        }
    }

    return surface;
}

std::vector<std::uint8_t> bytes_of(const IndexedSurface& surface) {
    return {surface.pixels().begin(), surface.pixels().end()};
}

void upload(const GPU& gpu, CPUPicture& picture, const IndexedSurface& surface) {
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(picture.upload(commands.get(), surface));
    must(commands.submit());
}

}  // namespace

TEST_CASE("a CPU picture is all 0, and then holds the whole of the surface uploaded last", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const std::string driver = GENERATE(from_range(drivers()));
    INFO("driver " << driver);
    const GPU gpu = make_gpu(driver);
    CPUPicture picture = must(CPUPicture::create(gpu.device, WIDTH, HEIGHT));
    CHECK(picture.width() == WIDTH);
    CHECK(picture.height() == HEIGHT);
    // A new picture is all 0.
    CHECK(read_back(gpu, picture.indices(), WIDTH, HEIGHT, 1) == bytes_of(IndexedSurface(WIDTH, HEIGHT)));

    // Twice in one command buffer: the second upload is the one held.
    const IndexedSurface first = pattern(1);
    const IndexedSurface second = pattern(100);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(picture.upload(commands.get(), first));
    must(picture.upload(commands.get(), second));
    must(commands.submit());
    CHECK(read_back(gpu, picture.indices(), WIDTH, HEIGHT, 1) == bytes_of(second));

    // And in a frame after it.
    upload(gpu, picture, first);
    CHECK(read_back(gpu, picture.indices(), WIDTH, HEIGHT, 1) == bytes_of(first));
}

TEST_CASE("a CPU picture refuses a surface of another size, and keeps what it holds", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    CPUPicture picture = must(CPUPicture::create(gpu.device, WIDTH, HEIGHT));
    const IndexedSurface held = pattern(1);
    upload(gpu, picture, held);

    const IndexedSurface narrower(WIDTH - 1, HEIGHT);
    const IndexedSurface taller(WIDTH, HEIGHT + 1);
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    CHECK_FALSE(picture.upload(commands.get(), narrower).has_value());
    CHECK_FALSE(picture.upload(commands.get(), taller).has_value());
    must(commands.submit());
    CHECK(read_back(gpu, picture.indices(), WIDTH, HEIGHT, 1) == bytes_of(held));
}

TEST_CASE("a CPU picture needs a width and a height", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    CHECK_FALSE(CPUPicture::create(gpu.device, 0, HEIGHT).has_value());
    CHECK_FALSE(CPUPicture::create(gpu.device, WIDTH, -1).has_value());
}
