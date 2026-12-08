// SPDX-License-Identifier: GPL-3.0-or-later
// The Recorder's ops run by the OpRaster draw what the CPU backend's
// SurfaceRaster draws: random frames of every raster write, with the picture
// changing between writes, on random surfaces and clip rectangles, and frames
// one after another on one target, with pictures kept, changed in place and
// retired.
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <support/op_raster.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <random>
#include <span>
#include <vector>

using wh::renderer::BlendTable;
using wh::renderer::BlitRequest;
using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::SurfaceBlit;
using wh::renderer::cpu::SurfaceRaster;
using wh::renderer::gpu::Recorder;
using wh::renderer::gpu::testing::OpRaster;

namespace {

constexpr std::int32_t ROTATION_SHIFT = 16;

BlendTable make_table() {
    BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index * 7) ^ (index >> 8U));
    }

    return table;
}

}  // namespace

TEST_CASE("the recorder's ops run by the op raster draw what SurfaceRaster draws", "[replay]") {
    constexpr std::int32_t SIZE = 12;
    constexpr int RUNS = 20000;
    constexpr int WRITES = 4;
    const BlendTable table = make_table();
    std::mt19937 random(20261104);
    const auto next = [&](std::int32_t count) {
        return static_cast<std::int32_t>(random() % static_cast<std::uint32_t>(count));
    };
    const auto pixel = [&] { return next(2) == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(next(256)); };

    for (int run = 0; run < RUNS; ++run) {
        IndexedSurface drawn(SIZE, SIZE);
        SurfaceRaster raster(drawn);
        std::ranges::generate(drawn.bytes(), pixel);
        IndexedSurface replayed(SIZE, SIZE);
        std::ranges::copy(drawn.pixels(), replayed.bytes().begin());
        Recorder recorder(SIZE, SIZE);
        OpRaster replay;

        const ClipRect clip{.left = next(6), .top = next(5), .right = SIZE - next(6), .bottom = SIZE - next(5)};
        raster.set_clip(clip);
        recorder.set_clip(clip);

        // A picture whose bytes may stop short of its last row.
        const std::int32_t width = next(7);
        const std::int32_t height = next(6);
        const std::int32_t stride = width + next(3);
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(stride * height));
        std::ranges::generate(bytes, pixel);

        bytes.resize(bytes.size() - std::min<std::size_t>(static_cast<std::size_t>(next(4)), bytes.size()));
        const ImageView image{.width = width, .height = height, .stride = stride, .pixels = bytes};
        INFO("run " << run);

        for (int write = 0; write < WRITES; ++write) {
            const BlitRequest request{
                .x = next(SIZE + 8) - 4,
                .y = next(SIZE + 8) - 4,
                .width = next(16) - 2,
                .height = next(16) - 2,
                .source = image,
                .source_x = next(9) - 2,
                .source_y = next(8) - 2,
                .table = next(2) == 0 ? &table : nullptr,
                .transform = ((next(18) - 1) << ROTATION_SHIFT) | next(7),
            };

            switch (next(5)) {
            case 0: {
                // Their answers are the recorder tests' business.
                [[maybe_unused]] const auto drawn_blit = raster.blit(request);
                [[maybe_unused]] const auto recorded_blit = recorder.blit(request);
                break;
            }
            case 1: {
                const auto parity = static_cast<std::uint32_t>(next(4));
                raster.dither(request, parity);
                recorder.dither(request, parity);
                break;
            }
            case 2: {
                const SurfaceBlit blit{.source = image,
                                       .x = request.x,
                                       .y = request.y,
                                       .width = request.width,
                                       .height = request.height,
                                       .keyed = next(2) == 0};
                static_cast<void>(raster.blit_surface(blit));
                static_cast<void>(recorder.blit_surface(blit));
                break;
            }
            case 3: {
                // The driver clips a fill itself.
                const ClipRect area{.left = clip.left + next(3),
                                    .top = clip.top + next(3),
                                    .right = clip.right - next(3),
                                    .bottom = clip.bottom - next(3)};
                const std::int32_t colour = next(256);
                if (area.right >= area.left) {
                    raster.fill(area, colour);
                    recorder.fill(area, colour);
                }

                break;
            }
            default: {
                const std::int32_t colour = next(1024);
                raster.put_pixel(request.x, request.y, colour);
                recorder.put_pixel(request.x, request.y, colour);
                break;
            }
            }

            // The picture may change before the next write reads it.
            if (!bytes.empty() && next(4) == 0) {
                bytes[static_cast<std::size_t>(next(static_cast<std::int32_t>(bytes.size())))] = pixel();
            }
        }

        replay.run(recorder.take(), replayed);
        REQUIRE(std::ranges::equal(drawn.pixels(), replayed.pixels()));
    }
}

TEST_CASE("frames drawn one after another on one target draw what SurfaceRaster draws", "[replay]") {
    constexpr std::int32_t SIZE = 8;
    // The takes a picture stays on the GPU unread.
    constexpr std::int32_t KEPT_FRAMES = 250;
    IndexedSurface drawn(SIZE, SIZE);
    SurfaceRaster raster(drawn);
    IndexedSurface replayed(SIZE, SIZE);
    Recorder recorder(SIZE, SIZE);
    OpRaster replay;

    // Two views into one buffer: a square and the strip after it.
    std::vector<std::uint8_t> bytes{1, 2, 3, 4, 5, 6};
    const ImageView square{.width = 2, .height = 2, .stride = 2, .pixels = std::span(bytes).first(4)};
    const ImageView strip{.width = 2, .height = 1, .stride = 2, .pixels = std::span(bytes).subspan(4)};
    const auto blit = [&](const ImageView& image, std::int32_t x, std::int32_t y) {
        const BlitRequest request{.x = x, .y = y, .width = image.width, .height = image.height, .source = image};
        REQUIRE(raster.blit(request).has_value());
        REQUIRE(recorder.blit(request).has_value());
    };
    const auto frame = [&] {
        replay.run(recorder.take(), replayed);
        REQUIRE(std::ranges::equal(drawn.pixels(), replayed.pixels()));
    };

    blit(square, 0, 0);
    blit(strip, 4, 0);
    frame();
    CHECK(replay.textures() == 2);

    // Changed in place between two draws of one frame: the first draw keeps
    // the bytes it read, and the old versions go after the frame.
    blit(square, 0, 2);
    bytes[0] = 9;
    bytes[5] = 8;
    blit(square, 2, 2);
    blit(strip, 4, 4);
    frame();
    CHECK(replay.textures() == 2);

    // Unread for KEPT_FRAMES takes, both go at the next.
    for (std::int32_t take = 0; take < KEPT_FRAMES; ++take) {
        frame();
    }

    CHECK(replay.textures() == 2);
    frame();
    CHECK(replay.textures() == 0);

    // Read after they went, a picture is uploaded again.
    blit(strip, 0, 6);
    frame();
    CHECK(replay.textures() == 1);
}
