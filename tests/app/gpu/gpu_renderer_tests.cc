// SPDX-License-Identifier: GPL-3.0-or-later
// The GPU renderer draws what the op raster draws: random frames of every
// raster write, with the pictures changing between writes, each read back
// from the GPU once it is drawn, on every GPU driver the machine has, so each
// shader format is drawn with; and the layer each op draws, and the pixels
// the casting layers drew, beside the indices. Without a GPU the tests skip.
#include <under_copies.hh>

#include <wh/gpu/gpu_renderer.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/layers.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>

#include <support/gpu_support.hh>
#include <support/op_raster.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <SDL3/SDL_gpu.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <format>
#include <random>
#include <span>
#include <string>
#include <utility>
#include <vector>

using wh::gpu::GPURenderer;
using wh::gpu::plan_under_copies;
using wh::gpu::testing::drivers;
using wh::gpu::testing::GPU;
using wh::gpu::testing::make_gpu;
using wh::gpu::testing::must;
using wh::renderer::BlendTable;
using wh::renderer::BlitRequest;
using wh::renderer::BlitRule;
using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::gpu::Blit;
using wh::renderer::gpu::Dither;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Layer;
using wh::renderer::gpu::LayerMark;
using wh::renderer::gpu::Op;
using wh::renderer::gpu::Pixel;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::Recorder;
using wh::renderer::gpu::Texture;
using wh::renderer::gpu::TextureId;
using wh::renderer::gpu::testing::OpRaster;
using wh::sdl::CommandBuffer;
using wh::sdl::gpu_available;

namespace {

// Rows of a length no row alignment rounds to.
constexpr std::int32_t WIDTH = 97;
constexpr std::int32_t HEIGHT = 61;
constexpr ClipRect WHOLE{.left = 0, .top = 0, .right = WIDTH, .bottom = HEIGHT};
constexpr ClipRect CORNER{.left = 0, .top = 0, .right = 1, .bottom = 1};
constexpr TextureId HELD{1};
constexpr TextureId UNKNOWN{99};

void draw(const GPU& gpu, GPURenderer& renderer, const FrameOps& frame, std::span<const LayerMark> layers = {}) {
    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    must(renderer.draw(commands.get(), frame, layers));
    must(commands.submit());
}

// The index target's bytes, row by row, once the GPU has done all it was
// given.
std::vector<std::uint8_t> read_back(const GPU& gpu, const GPURenderer& renderer) {
    return wh::gpu::testing::read_back(gpu, renderer.indices(), renderer.width(), renderer.height(), 1);
}

// A plane beside the index target, as `read_back` reads the target.
std::vector<std::uint8_t> read_plane(const GPU& gpu, const GPURenderer& renderer, SDL_GPUTexture* plane) {
    return wh::gpu::testing::read_back(gpu, plane, renderer.width(), renderer.height(), 1);
}

// A plane of `value`, with `value` written over each of `areas`.
struct PlaneArea {
    ClipRect area;
    std::uint8_t value = 0;
};

std::vector<std::uint8_t> plane_of(std::uint8_t value, std::span<const PlaneArea> areas) {
    const auto width = static_cast<std::size_t>(WIDTH);
    std::vector<std::uint8_t> plane(width * HEIGHT, value);
    for (const PlaneArea& written : areas) {
        for (std::int32_t y = written.area.top; y < written.area.bottom; ++y) {
            for (std::int32_t x = written.area.left; x < written.area.right; ++x) {
                plane.at((static_cast<std::size_t>(y) * width) + static_cast<std::size_t>(x)) = written.value;
            }
        }
    }

    return plane;
}

// The first pixel of a plane that differs, or "".
std::string first_plane_difference(const std::vector<std::uint8_t>& drawn, const std::vector<std::uint8_t>& expected) {
    for (std::size_t at = 0; at < expected.size(); ++at) {
        if (drawn.at(at) != expected[at]) {
            const std::size_t width = WIDTH;
            return std::format("pixel ({}, {}): drawn {}, expected {}", at % width, at / width, drawn.at(at),
                               expected[at]);
        }
    }

    return {};
}

std::uint8_t layer_value(Layer layer) { return std::to_underlying(layer); }

// The pictures the frames draw: rows wider than they are, the last rows
// short of bytes, and a lone pixel.
struct Shape {
    std::int32_t width = 0;
    std::int32_t height = 0;
    std::int32_t stride = 0;
    std::int32_t missing = 0;
};

constexpr std::array<Shape, 3> SHAPES{{
    {.width = 13, .height = 9, .stride = 16, .missing = 0},
    {.width = 24, .height = 20, .stride = 24, .missing = 5},
    {.width = 1, .height = 1, .stride = 1, .missing = 0},
}};

BlendTable make_table() {
    BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index * 7) ^ (index >> 8U));
    }

    return table;
}

// The first pixel the GPU drew otherwise than the op raster, or "".
std::string first_difference(const std::vector<std::uint8_t>& drawn, const IndexedSurface& expected) {
    std::size_t at = 0;
    for (std::int32_t y = 0; y < expected.height(); ++y) {
        for (std::int32_t x = 0; x < expected.width(); ++x, ++at) {
            const std::uint8_t gpu = drawn.at(at);
            if (gpu != expected.at(x, y)) {
                return std::format("pixel ({}, {}): the GPU drew {}, the op raster {}", x, y, gpu, expected.at(x, y));
            }
        }
    }

    return {};
}

}  // namespace

TEST_CASE("the GPU draws a frame's ops as the op raster does", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // Past Recorder::KEPT_FRAMES, so pictures no frame reads retire.
    constexpr int FRAMES = 300;
    // The frames that may read the last picture; the rest leave it unread.
    constexpr int EARLY = 20;
    constexpr std::int32_t WRITES = 24;
    constexpr std::int32_t KINDS = 6;
    constexpr std::int32_t RUN = 64;
    // Pixels of one run that often land on each other, so the later must win.
    constexpr std::int32_t CROWDED = 6;
    // How far past the target a write may reach, for the clip to cut.
    constexpr std::int32_t PAST = 8;
    // How far past a picture a blit may start reading.
    constexpr std::int32_t BEYOND = 3;
    constexpr std::int32_t BLIT_WIDTH = 40;
    constexpr std::int32_t BLIT_HEIGHT = 30;
    constexpr std::int32_t ROTATION_SHIFT = 16;
    // Ids -1 to 16, and modes 0 to 6, those that draw nothing too.
    constexpr std::int32_t ROTATIONS = 18;
    constexpr std::int32_t MODES = 7;
    constexpr std::int32_t PARITIES = 4;

    const std::string driver = GENERATE(from_range(drivers()));
    INFO("driver " << driver);
    const GPU gpu = make_gpu(driver);
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    Recorder recorder(WIDTH, HEIGHT);
    OpRaster replay;
    IndexedSurface expected(WIDTH, HEIGHT);
    const BlendTable table = make_table();
    std::mt19937 random(20261103);
    const auto next = [&](std::int32_t count) {
        return static_cast<std::int32_t>(random() % static_cast<std::uint32_t>(count));
    };
    const auto interval = [&](std::int32_t size) {
        const std::int32_t first = next(size);
        return std::pair{first, first + 1 + next(size - first)};
    };
    const auto pixel = [&] { return next(2) == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(next(256)); };

    std::vector<std::vector<std::uint8_t>> pictures;
    for (const Shape& shape : SHAPES) {
        std::vector<std::uint8_t>& bytes =
            pictures.emplace_back(static_cast<std::size_t>((shape.stride * shape.height) - shape.missing));
        std::ranges::generate(bytes, pixel);
    }

    CHECK(first_difference(read_back(gpu, renderer), expected) == "");
    for (int frame = 0; frame < FRAMES; ++frame) {
        const std::int32_t shown = static_cast<std::int32_t>(SHAPES.size()) - (frame < EARLY ? 0 : 1);
        const auto picture = static_cast<std::size_t>(next(shown));
        const Shape& shape = SHAPES.at(picture);
        const ImageView image{
            .width = shape.width, .height = shape.height, .stride = shape.stride, .pixels = pictures.at(picture)};
        const std::int32_t writes = next(WRITES);
        for (std::int32_t write = 0; write < writes; ++write) {
            const BlitRequest request{
                .x = next(WIDTH + (2 * PAST)) - PAST,
                .y = next(HEIGHT + (2 * PAST)) - PAST,
                .width = next(BLIT_WIDTH) - 2,
                .height = next(BLIT_HEIGHT) - 2,
                .source = image,
                .source_x = next(shape.width + (2 * BEYOND)) - BEYOND,
                .source_y = next(shape.height + (2 * BEYOND)) - BEYOND,
                .table = next(2) == 0 ? &table : nullptr,
                .transform = ((next(ROTATIONS) - 1) << ROTATION_SHIFT) | next(MODES),
            };

            const std::int32_t kind = next(KINDS);
            if (kind == 0) {
                const auto [left, right] = interval(WIDTH);
                const auto [top, bottom] = interval(HEIGHT);
                recorder.set_clip(next(2) == 0 ? WHOLE
                                               : ClipRect{.left = left, .top = top, .right = right, .bottom = bottom});
            } else if (kind == 1) {
                const auto [left, right] = interval(WIDTH);
                const auto [top, bottom] = interval(HEIGHT);
                recorder.fill({.left = left, .top = top, .right = right, .bottom = bottom}, next(256));
            } else if (kind == 2) {
                const bool crowded = next(2) == 0;
                const std::int32_t pixels = 1 + next(RUN);
                for (std::int32_t plotted = 0; plotted < pixels; ++plotted) {
                    const std::int32_t x = crowded ? next(CROWDED) : next(WIDTH + (2 * PAST)) - PAST;
                    const std::int32_t y = crowded ? next(CROWDED) : next(HEIGHT + (2 * PAST)) - PAST;
                    recorder.put_pixel(x, y, next(256));
                }
            } else if (kind == 3) {
                // Its answer is the recorder tests' business.
                [[maybe_unused]] const auto answer = recorder.blit(request);
            } else if (kind == 4) {
                recorder.dither(request, static_cast<std::uint32_t>(next(PARITIES)));
            } else {
                [[maybe_unused]] const bool whole = recorder.blit_surface({.source = image,
                                                                           .x = request.x,
                                                                           .y = request.y,
                                                                           .width = request.width,
                                                                           .height = request.height,
                                                                           .keyed = next(2) == 0});
            }

            // The picture may change before the next write reads it.
            if (next(4) == 0) {
                std::vector<std::uint8_t>& bytes = pictures.at(picture);
                bytes.at(static_cast<std::size_t>(next(static_cast<std::int32_t>(bytes.size())))) = pixel();
            }
        }

        const FrameOps ops = recorder.take();
        replay.run(ops, expected);
        draw(gpu, renderer, ops);
        INFO("frame " << frame);
        REQUIRE(first_difference(read_back(gpu, renderer), expected) == "");
    }
}

TEST_CASE("a run without pixels draws nothing", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t COLOUR = 9;

    const std::string driver = GENERATE(from_range(drivers()));
    INFO("driver " << driver);
    const GPU gpu = make_gpu(driver);
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.ops.emplace_back(Pixels{});
    frame.ops.emplace_back(Fill{.area = {.left = 2, .top = 3, .right = 5, .bottom = 4}, .colour = COLOUR});
    frame.ops.emplace_back(Pixels{.pixels = {Pixel{.x = 1, .y = 1, .colour = COLOUR}}});
    IndexedSurface expected(WIDTH, HEIGHT);
    OpRaster().run(frame, expected);

    draw(gpu, renderer, frame);
    CHECK(first_difference(read_back(gpu, renderer), expected) == "");
}

TEST_CASE("a frame that reads a texture the GPU does not hold is refused whole", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t COLOUR = 7;

    const GPU gpu = make_gpu();
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    FrameOps frame;
    frame.textures.push_back(Texture{.id = HELD, .width = 1, .height = 1, .stride = 1, .pixels = {COLOUR}});
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = COLOUR});
    frame.ops.push_back(
        GENERATE(Op{Blit{.area = CORNER, .source = UNKNOWN, .written = 1}},
                 Op{Blit{.area = CORNER, .source = HELD, .rule = BlitRule::KEYED, .table = UNKNOWN, .written = 1}},
                 Op{Dither{.area = CORNER, .source = UNKNOWN}}));

    CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
    CHECK_FALSE(renderer.draw(commands.get(), frame).has_value());
    must(commands.submit());
    CHECK(first_difference(read_back(gpu, renderer), IndexedSurface(WIDTH, HEIGHT)) == "");
}

TEST_CASE("after a draw that fails the GPU holds no texture, and draws again once the recorder forgets", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t COLOUR = 5;

    const GPU gpu = make_gpu();
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    Recorder recorder(WIDTH, HEIGHT);
    OpRaster replay;
    IndexedSurface expected(WIDTH, HEIGHT);
    const std::vector<std::uint8_t> pixels(4, COLOUR);
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = pixels};
    const auto refused = [&](const FrameOps& frame) {
        CommandBuffer commands = must(CommandBuffer::acquire(gpu.device));
        const bool failed = !renderer.draw(commands.get(), frame).has_value();
        must(commands.submit());
        return failed;
    };

    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    FrameOps frame = recorder.take();
    replay.run(frame, expected);
    draw(gpu, renderer, frame);

    FrameOps unknown;
    unknown.ops.emplace_back(Blit{.area = CORNER, .source = UNKNOWN, .written = 1});
    CHECK(refused(unknown));

    // The picture the GPU let go, which the recorder still counts as held.
    REQUIRE(recorder.blit({.x = 4, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    CHECK(refused(recorder.take()));

    recorder.forget();
    REQUIRE(recorder.blit({.x = 8, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    frame = recorder.take();
    replay.run(frame, expected);
    draw(gpu, renderer, frame);
    CHECK(first_difference(read_back(gpu, renderer), expected) == "");
}

TEST_CASE("a resized target starts all 0, and the textures the GPU holds stay for the frames after", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint8_t COLOUR = 7;
    constexpr std::int32_t WIDER = WIDTH + 6;
    constexpr std::int32_t TALLER = HEIGHT + 2;

    const GPU gpu = make_gpu();
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    Recorder recorder(WIDTH, HEIGHT);
    const std::vector<std::uint8_t> pixels(4, COLOUR);
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = pixels};
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    const FrameOps first = recorder.take();
    OpRaster replay;
    IndexedSurface before(WIDTH, HEIGHT);
    replay.run(first, before);
    draw(gpu, renderer, first);

    must(renderer.resize(gpu.device, WIDER, TALLER));
    recorder.resize(WIDER, TALLER);
    CHECK(renderer.width() == WIDER);
    CHECK(renderer.height() == TALLER);
    CHECK(std::ranges::all_of(read_back(gpu, renderer), [](std::uint8_t index) { return index == 0; }));

    // The picture is read past the old target's corner, and not sent again.
    REQUIRE(recorder.blit({.x = WIDER - 2, .y = TALLER - 2, .width = 2, .height = 2, .source = image}).has_value());
    const FrameOps frame = recorder.take();
    REQUIRE(frame.textures.empty());
    draw(gpu, renderer, frame);
    IndexedSurface expected(WIDER, TALLER);
    replay.run(frame, expected);
    CHECK(first_difference(read_back(gpu, renderer), expected) == "");

    // No target has no size, and the renderer stays as it was.
    CHECK_FALSE(renderer.resize(gpu.device, 0, TALLER).has_value());
    CHECK(renderer.width() == WIDER);
    must(renderer.resize(gpu.device, WIDER, TALLER));
}

TEST_CASE("an index target needs a width and a height", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    CHECK_FALSE(GPURenderer::create(gpu.device, 0, HEIGHT).has_value());
    CHECK_FALSE(GPURenderer::create(gpu.device, WIDTH, -1).has_value());
}

TEST_CASE("each op writes its layer beside its index, and the land's and the things' ops mark what they drew cast",
          "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr ClipRect LAND{.left = 10, .top = 10, .right = 30, .bottom = 20};
    constexpr ClipRect THING{.left = 40, .top = 5, .right = 42, .bottom = 6};
    constexpr ClipRect WATER{.left = 20, .top = 15, .right = 50, .bottom = 25};
    // Over the land, read from what it draws over, so the frame breaks its
    // pass before it.
    constexpr ClipRect OVER_LAND{.left = 12, .top = 12, .right = 14, .bottom = 14};
    constexpr ClipRect HUD{.left = 0, .top = 0, .right = 5, .bottom = 5};
    constexpr std::uint8_t CAST = 1;

    const std::string driver = GENERATE(from_range(drivers()));
    INFO("driver " << driver);
    const GPU gpu = make_gpu(driver);
    GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));

    FrameOps frame;
    frame.textures.push_back(Texture{.id = HELD, .width = 2, .height = 2, .stride = 2, .pixels = {6, 6, 6, 6}});
    frame.ops.emplace_back(Fill{.area = WHOLE, .colour = 1});
    frame.ops.emplace_back(Fill{.area = LAND, .colour = 2});
    frame.ops.emplace_back(Pixels{.pixels = {Pixel{.x = THING.left, .y = THING.top, .colour = 3},
                                             Pixel{.x = THING.left + 1, .y = THING.top, .colour = 3}}});
    frame.ops.emplace_back(Fill{.area = WATER, .colour = 4});
    frame.ops.emplace_back(Blit{.area = OVER_LAND, .source = HELD, .rule = BlitRule::OVER_OPAQUE, .written = 4});
    frame.ops.emplace_back(Fill{.area = HUD, .colour = 5});
    REQUIRE_FALSE(plan_under_copies(frame.ops, WIDTH, HEIGHT).empty());
    const std::vector<LayerMark> marks{{.first_op = 1, .layer = Layer::LAND},
                                       {.first_op = 2, .layer = Layer::OBJECT},
                                       {.first_op = 3, .layer = Layer::WATER},
                                       {.first_op = 4, .layer = Layer::BACK},
                                       {.first_op = 5, .layer = Layer::HUD}};
    IndexedSurface expected(WIDTH, HEIGHT);
    OpRaster().run(frame, expected);

    draw(gpu, renderer, frame, marks);
    CHECK(first_difference(read_back(gpu, renderer), expected) == "");
    const std::vector<PlaneArea> layers{{.area = LAND, .value = layer_value(Layer::LAND)},
                                        {.area = THING, .value = layer_value(Layer::OBJECT)},
                                        {.area = WATER, .value = layer_value(Layer::WATER)},
                                        {.area = OVER_LAND, .value = layer_value(Layer::BACK)},
                                        {.area = HUD, .value = layer_value(Layer::HUD)}};
    CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.layers()),
                                 plane_of(layer_value(Layer::BACK), layers)) == "");
    // What covers a caster's pixels later keeps them cast, after the pass
    // breaks too.
    const std::vector<PlaneArea> casts{{.area = LAND, .value = CAST}, {.area = THING, .value = CAST}};
    CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.casts()), plane_of(0, casts)) == "");

    SECTION("a frame without marks draws BACK, and casts nothing") {
        FrameOps next;
        next.ops.emplace_back(Fill{.area = WHOLE, .colour = 1});
        draw(gpu, renderer, next);
        CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.layers()),
                                     plane_of(layer_value(Layer::BACK), {})) == "");
        CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.casts()), plane_of(0, {})) == "");
    }
}

TEST_CASE("a new target's layers are all BACK and nothing is cast", "[gpu]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const GPU gpu = make_gpu();
    const GPURenderer renderer = must(GPURenderer::create(gpu.device, WIDTH, HEIGHT));
    CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.layers()),
                                 plane_of(layer_value(Layer::BACK), {})) == "");
    CHECK(first_plane_difference(read_plane(gpu, renderer, renderer.casts()), plane_of(0, {})) == "");
}
