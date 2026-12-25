// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::gpu::Recorder: the display driver's pixel writes recorded as
// ops. What each write records; its answers and faults, which are the CPU
// backend's SurfaceRaster's; and the textures the ops read, each uploaded
// once and retired when it is replaced or long unread.
#include <wh/renderer/cpu/surface_raster.hh>
#include <wh/renderer/gpu/frame_ops.hh>
#include <wh/renderer/gpu/ops.hh>
#include <wh/renderer/gpu/recorder.hh>
#include <wh/renderer/gpu/texture.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/renderer/raster/raster.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <random>
#include <span>
#include <variant>
#include <vector>

using wh::renderer::BlendTable;
using wh::renderer::BlitAxis;
using wh::renderer::BlitFault;
using wh::renderer::BlitPlan;
using wh::renderer::BlitRequest;
using wh::renderer::BlitRule;
using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedSurface;
using wh::renderer::plan_blit;
using wh::renderer::SurfaceBlit;
using wh::renderer::cpu::SurfaceRaster;
using wh::renderer::gpu::Blit;
using wh::renderer::gpu::Dither;
using wh::renderer::gpu::Fill;
using wh::renderer::gpu::FrameOps;
using wh::renderer::gpu::Pixels;
using wh::renderer::gpu::Recorder;
using wh::renderer::gpu::TextureId;

namespace {

constexpr std::int32_t ROTATION_SHIFT = 16;
constexpr std::int32_t KEYED = 1;
constexpr std::int32_t MIRRORED_Y = 2;
constexpr std::int32_t COLLIDE = 5;
// The takes a picture stays on the GPU unread.
constexpr std::int32_t KEPT_FRAMES = 250;

std::int32_t transform(std::int32_t rotation, std::int32_t mode) { return (rotation << ROTATION_SHIFT) | mode; }

BlendTable make_table() {
    BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table[index] = static_cast<std::uint8_t>((index * 7) ^ (index >> 8U));
    }

    return table;
}

std::int64_t pixel_count(const ClipRect& area) {
    return static_cast<std::int64_t>(area.right - area.left) * (area.bottom - area.top);
}

}  // namespace

TEST_CASE("a recorder answers with its size and clip", "[recorder]") {
    Recorder recorder(5, 3);
    CHECK(recorder.width() == 5);
    CHECK(recorder.height() == 3);
    CHECK(recorder.clip() == ClipRect{.left = 0, .top = 0, .right = 5, .bottom = 3});

    recorder.set_clip({.left = 1, .top = 0, .right = 4, .bottom = 2});
    CHECK(recorder.clip() == ClipRect{.left = 1, .top = 0, .right = 4, .bottom = 2});
}

TEST_CASE("pixels plotted one after another share an op, and those outside the clip are left out", "[recorder]") {
    Recorder recorder(4, 4);
    recorder.set_clip({.left = 1, .top = 1, .right = 3, .bottom = 3});
    recorder.put_pixel(1, 1, 0x103);
    recorder.put_pixel(0, 1, 9);
    recorder.put_pixel(3, 1, 9);
    recorder.put_pixel(1, 0, 9);
    recorder.put_pixel(1, 3, 9);
    recorder.put_pixel(2, 2, 4);
    recorder.fill({.left = 1, .top = 1, .right = 2, .bottom = 2}, 5);
    recorder.put_pixel(2, 1, 6);

    const FrameOps frame = recorder.take();
    REQUIRE(frame.ops.size() == 3);

    const auto& first = std::get<Pixels>(frame.ops[0]).pixels;
    REQUIRE(first.size() == 2);
    CHECK(first[0].x == 1);
    CHECK(first[0].y == 1);
    CHECK(first[0].colour == 3);
    CHECK(first[1].x == 2);
    CHECK(first[1].y == 2);
    CHECK(first[1].colour == 4);
    CHECK(std::holds_alternative<Fill>(frame.ops[1]));

    const auto& last = std::get<Pixels>(frame.ops[2]).pixels;
    REQUIRE(last.size() == 1);
    CHECK(last[0].colour == 6);
}

TEST_CASE("starting an op counts the ops so far, and the next pixel starts that op", "[recorder]") {
    Recorder recorder(4, 4);
    CHECK(recorder.start_op() == 0);
    recorder.put_pixel(0, 0, 1);
    recorder.put_pixel(1, 0, 2);
    CHECK(recorder.start_op() == 1);
    recorder.put_pixel(2, 0, 3);
    recorder.put_pixel(3, 0, 4);
    // After a started op and a fill, the pixels that follow share their op.
    CHECK(recorder.start_op() == 2);
    recorder.fill({.left = 0, .top = 1, .right = 1, .bottom = 2}, 5);
    recorder.put_pixel(0, 2, 6);
    recorder.put_pixel(1, 2, 7);

    const FrameOps frame = recorder.take();
    REQUIRE(frame.ops.size() == 4);
    CHECK(std::get<Pixels>(frame.ops[0]).pixels.size() == 2);
    CHECK(std::get<Pixels>(frame.ops[1]).pixels.size() == 2);
    CHECK(std::holds_alternative<Fill>(frame.ops[2]));
    CHECK(std::get<Pixels>(frame.ops[3]).pixels.size() == 2);

    // An op started as the last frame ended is gone with it.
    CHECK(recorder.start_op() == 0);
    static_cast<void>(recorder.take());
    recorder.put_pixel(0, 0, 1);
    recorder.put_pixel(1, 0, 2);
    const FrameOps next = recorder.take();
    REQUIRE(next.ops.size() == 1);
    CHECK(std::get<Pixels>(next.ops[0]).pixels.size() == 2);
}

TEST_CASE("a fill records its area and its colour's low byte, and an empty one records nothing", "[recorder]") {
    Recorder recorder(4, 4);
    recorder.fill({.left = 1, .top = 1, .right = 3, .bottom = 2}, 0x207);
    recorder.fill({.left = 2, .top = 1, .right = 2, .bottom = 3}, 1);
    recorder.fill({.left = 1, .top = 2, .right = 3, .bottom = 2}, 1);

    const FrameOps frame = recorder.take();
    REQUIRE(frame.ops.size() == 1);
    const auto& fill = std::get<Fill>(frame.ops[0]);
    CHECK(fill.area == ClipRect{.left = 1, .top = 1, .right = 3, .bottom = 2});
    CHECK(fill.colour == 7);
}

TEST_CASE("a blit records the area, the reading and the rule of its plan, and the picture it reads", "[recorder]") {
    Recorder recorder(8, 8);
    recorder.set_clip({.left = 1, .top = 1, .right = 7, .bottom = 7});
    const std::array<std::uint8_t, 6> bytes{1, 2, 3, 4, 5, 6};
    const ImageView image{.width = 3, .height = 2, .stride = 3, .pixels = bytes};
    const BlitRequest request{
        .x = 0, .y = 2, .width = 3, .height = 2, .source = image, .transform = transform(MIRRORED_Y, KEYED)};
    const std::optional<BlitPlan> plan = plan_blit(recorder.clip(), request);
    REQUIRE(plan.has_value());
    REQUIRE_FALSE(plan.value().written.has_value());

    REQUIRE(recorder.blit(request).has_value());

    const FrameOps frame = recorder.take();
    REQUIRE(frame.ops.size() == 1);
    const auto& blit = std::get<Blit>(frame.ops[0]);
    CHECK(blit.area == plan.value().area);
    CHECK(blit.origin_x == plan.value().origin_x);
    CHECK(blit.origin_y == plan.value().origin_y);
    CHECK(blit.read_x == plan.value().read_x);
    CHECK(blit.read_y == plan.value().read_y);
    CHECK(blit.read_y == BlitAxis{.from_rows = true, .backward = true});
    CHECK(blit.rule == BlitRule::KEYED);
    CHECK_FALSE(blit.table.has_value());
    CHECK(blit.written == pixel_count(plan.value().area));

    REQUIRE(frame.textures.size() == 1);
    CHECK(frame.textures[0].id == blit.source);
    CHECK(frame.textures[0].width == 3);
    CHECK(frame.textures[0].height == 2);
    CHECK(frame.textures[0].stride == 3);
    CHECK(std::ranges::equal(frame.textures[0].pixels, bytes));
}

TEST_CASE("only the keyed rules record the blend table they blend through", "[recorder]") {
    Recorder recorder(8, 8);
    const BlendTable table = make_table();
    const std::array<std::uint8_t, 4> bytes{1, 2, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = bytes};
    const BlitRequest keyed{
        .x = 0, .y = 0, .width = 2, .height = 2, .source = image, .table = &table, .transform = transform(1, KEYED)};
    BlitRequest grouped = keyed;
    grouped.transform = transform(0, KEYED);
    BlitRequest copied = keyed;
    copied.transform = 0;
    BlitRequest plain = keyed;
    plain.table = nullptr;

    REQUIRE(recorder.blit(keyed).has_value());
    REQUIRE(recorder.blit(grouped).has_value());
    REQUIRE(recorder.blit(copied).has_value());
    REQUIRE(recorder.blit(plain).has_value());

    const FrameOps frame = recorder.take();
    REQUIRE(frame.ops.size() == 4);
    const auto& first = std::get<Blit>(frame.ops[0]);
    const auto& second = std::get<Blit>(frame.ops[1]);
    CHECK(first.rule == BlitRule::KEYED);
    CHECK(second.rule == BlitRule::GROUPED);
    REQUIRE(first.table.has_value());
    CHECK(second.table == first.table);
    CHECK_FALSE(std::get<Blit>(frame.ops[2]).table.has_value());
    CHECK_FALSE(std::get<Blit>(frame.ops[3]).table.has_value());

    // The picture's texture, then the table's, a picture of 256 by 256.
    REQUIRE(frame.textures.size() == 2);
    const auto& uploaded = frame.textures[1];
    CHECK(uploaded.id == first.table.value());
    CHECK(uploaded.width == 256);
    CHECK(uploaded.height == 256);
    CHECK(uploaded.stride == 256);
    CHECK(std::ranges::equal(uploaded.pixels, table));
}

TEST_CASE("a blit that reads past its picture records the pixels before it and faults", "[recorder]") {
    Recorder recorder(8, 8);
    const std::array<std::uint8_t, 2> bytes{1, 2};
    const ImageView image{.width = 2, .height = 1, .stride = 2, .pixels = bytes};

    SECTION("a fault after the first row records that row") {
        const auto blitted = recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image});
        REQUIRE_FALSE(blitted.has_value());
        CHECK(blitted.error() == BlitFault::SOURCE_OUTSIDE);
        const FrameOps frame = recorder.take();
        REQUIRE(frame.ops.size() == 1);
        CHECK(std::get<Blit>(frame.ops[0]).written == 2);
    }

    SECTION("a fault at the first pixel records nothing") {
        const auto blitted =
            recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image, .source_x = 0, .source_y = 5});
        REQUIRE_FALSE(blitted.has_value());
        CHECK(blitted.error() == BlitFault::SOURCE_OUTSIDE);
        const FrameOps frame = recorder.take();
        CHECK(frame.ops.empty());
        CHECK(frame.textures.empty());
    }
}

TEST_CASE("a blit that writes nothing records nothing", "[recorder]") {
    Recorder recorder(8, 8);
    const std::array<std::uint8_t, 4> bytes{1, 2, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = bytes};
    CHECK(recorder.blit({.x = 0, .y = 0, .width = 0, .height = 2, .source = image}).has_value());
    CHECK(recorder.blit({.x = 9, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    CHECK(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image, .transform = transform(0, COLLIDE)})
              .has_value());

    const FrameOps frame = recorder.take();
    CHECK(frame.ops.empty());
    CHECK(frame.textures.empty());
}

TEST_CASE("a dither records its rectangle inside the clip, where it reads and its parity", "[recorder]") {
    Recorder recorder(4, 4);
    recorder.set_clip({.left = 1, .top = 1, .right = 3, .bottom = 3});
    const std::array<std::uint8_t, 4> bytes{1, 0, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = bytes};

    SECTION("the rectangle is cut to the clip and its reading moved with it") {
        recorder.dither({.x = -1, .y = 0, .width = 4, .height = 3, .source = image, .source_x = 2, .source_y = 1}, 1);
        const FrameOps frame = recorder.take();
        REQUIRE(frame.ops.size() == 1);
        const auto& dither = std::get<Dither>(frame.ops[0]);
        CHECK(dither.area == ClipRect{.left = 1, .top = 1, .right = 3, .bottom = 3});
        CHECK(dither.origin_x == 4);
        CHECK(dither.origin_y == 2);
        CHECK(dither.parity == 1);
        REQUIRE(frame.textures.size() == 1);
        CHECK(frame.textures[0].id == dither.source);
    }

    SECTION("an empty rectangle, or one outside the clip, records nothing") {
        recorder.dither({.x = 0, .y = 0, .width = 0, .height = 2, .source = image}, 0);
        recorder.dither({.x = 0, .y = 0, .width = 2, .height = 0, .source = image}, 0);
        recorder.dither({.x = 3, .y = 1, .width = 2, .height = 2, .source = image}, 0);
        recorder.dither({.x = 1, .y = 3, .width = 2, .height = 2, .source = image}, 0);
        CHECK(recorder.take().ops.empty());
    }
}

TEST_CASE("a surface blit records the rows it copies or keys, up to the first it cannot read", "[recorder]") {
    Recorder recorder(4, 4);
    const std::array<std::uint8_t, 6> bytes{1, 0, 3, 4, 5, 6};
    const ImageView image{.width = 3, .height = 2, .stride = 3, .pixels = bytes};

    SECTION("keyed or copied, cut to the clip") {
        CHECK(recorder.blit_surface({.source = image, .x = -1, .y = 1, .width = 3, .height = 2, .keyed = true}));
        CHECK(recorder.blit_surface({.source = image, .x = 0, .y = 0, .width = 3, .height = 2, .keyed = false}));
        const FrameOps frame = recorder.take();
        REQUIRE(frame.ops.size() == 2);
        const auto& keyed = std::get<Blit>(frame.ops[0]);
        CHECK(keyed.area == ClipRect{.left = 0, .top = 1, .right = 2, .bottom = 3});
        CHECK(keyed.origin_x == 1);
        CHECK(keyed.origin_y == 0);
        CHECK(keyed.read_x == BlitAxis{});
        CHECK(keyed.read_y == BlitAxis{.from_rows = true, .backward = false});
        CHECK(keyed.rule == BlitRule::KEYED);
        CHECK(keyed.written == 4);
        CHECK(std::get<Blit>(frame.ops[1]).rule == BlitRule::COPY);
        CHECK(frame.textures.size() == 1);
    }

    SECTION("a row past the picture's bytes ends it, and the blit answers false") {
        const ImageView short_image{.width = 2, .height = 2, .stride = 2, .pixels = std::span(bytes).first(3)};
        CHECK_FALSE(recorder.blit_surface({.source = short_image, .x = 0, .y = 0, .width = 2, .height = 2}));
        CHECK_FALSE(recorder.blit_surface({.source = short_image, .x = 0, .y = 0, .width = 4, .height = 2}));
        const FrameOps frame = recorder.take();
        REQUIRE(frame.ops.size() == 1);
        CHECK(std::get<Blit>(frame.ops[0]).written == 2);
    }

    SECTION("a rectangle outside the clip, or an empty one, records nothing") {
        recorder.set_clip({.left = 1, .top = 1, .right = 3, .bottom = 3});
        CHECK(recorder.blit_surface({.source = image, .x = 3, .y = 1, .width = 2, .height = 2}));
        CHECK(recorder.blit_surface({.source = image, .x = -1, .y = 1, .width = 2, .height = 2}));
        CHECK(recorder.blit_surface({.source = image, .x = 1, .y = 3, .width = 2, .height = 2}));
        CHECK(recorder.blit_surface({.source = image, .x = 1, .y = -1, .width = 2, .height = 2}));
        CHECK(recorder.blit_surface({.source = image, .x = 2, .y = 1, .width = 0, .height = 2}));
        CHECK(recorder.blit_surface({.source = image, .x = 1, .y = 2, .width = 2, .height = 0}));
        CHECK(recorder.take().ops.empty());
    }
}

TEST_CASE("a picture is uploaded once, again when its bytes change, and retired when long unread", "[recorder]") {
    Recorder recorder(4, 4);
    std::vector<std::uint8_t> pixels{1, 2, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = pixels};
    const BlitRequest request{.x = 0, .y = 0, .width = 2, .height = 2, .source = image, .transform = KEYED};

    REQUIRE(recorder.blit(request).has_value());
    REQUIRE(recorder.blit(request).has_value());
    FrameOps frame = recorder.take();
    REQUIRE(frame.textures.size() == 1);
    CHECK(frame.retired.empty());
    const TextureId first = frame.textures[0].id;
    CHECK(std::get<Blit>(frame.ops[0]).source == first);
    CHECK(std::get<Blit>(frame.ops[1]).source == first);

    // Changed between two draws of one frame: each draw reads its own
    // version, and the first is retired after the frame.
    REQUIRE(recorder.blit(request).has_value());
    pixels[0] = 9;
    REQUIRE(recorder.blit(request).has_value());
    frame = recorder.take();
    REQUIRE(frame.textures.size() == 1);
    const TextureId second = frame.textures[0].id;
    CHECK(second != first);
    CHECK(frame.textures[0].pixels[0] == 9);
    CHECK(std::get<Blit>(frame.ops[0]).source == first);
    CHECK(std::get<Blit>(frame.ops[1]).source == second);
    CHECK(frame.retired == std::vector{first});

    // Read again before it is retired, it is not uploaded again and its
    // count starts over.
    for (std::int32_t unread = 0; unread < KEPT_FRAMES; ++unread) {
        CHECK(recorder.take().retired.empty());
    }

    REQUIRE(recorder.blit(request).has_value());
    frame = recorder.take();
    CHECK(frame.textures.empty());
    CHECK(frame.retired.empty());

    // Unread for KEPT_FRAMES takes, it goes at the next.
    for (std::int32_t unread = 0; unread < KEPT_FRAMES; ++unread) {
        CHECK(recorder.take().retired.empty());
    }

    CHECK(recorder.take().retired == std::vector{second});

    // Read after it went, it is uploaded again.
    REQUIRE(recorder.blit(request).has_value());
    frame = recorder.take();
    REQUIRE(frame.textures.size() == 1);
    CHECK(frame.textures[0].id != second);
}

TEST_CASE("after forget, every texture is retired and each picture read is uploaded again", "[recorder]") {
    Recorder recorder(4, 4);
    const std::vector<std::uint8_t> first_pixels{1, 2, 3, 4};
    const std::vector<std::uint8_t> second_pixels{5, 6, 7, 8};
    const ImageView first_image{.width = 2, .height = 2, .stride = 2, .pixels = first_pixels};
    const ImageView second_image{.width = 2, .height = 2, .stride = 2, .pixels = second_pixels};
    const BlitRequest first_request{.x = 0, .y = 0, .width = 2, .height = 2, .source = first_image};
    const BlitRequest second_request{.x = 2, .y = 2, .width = 2, .height = 2, .source = second_image};

    REQUIRE(recorder.blit(first_request).has_value());
    REQUIRE(recorder.blit(second_request).has_value());
    FrameOps frame = recorder.take();
    REQUIRE(frame.textures.size() == 2);
    const TextureId first = frame.textures[0].id;
    const TextureId second = frame.textures[1].id;

    recorder.forget();
    REQUIRE(recorder.blit(first_request).has_value());
    frame = recorder.take();
    REQUIRE(frame.textures.size() == 1);
    CHECK(frame.textures[0].id != first);
    CHECK(frame.textures[0].id != second);
    CHECK(frame.textures[0].pixels == first_pixels);
    CHECK(std::get<Blit>(frame.ops[0]).source == frame.textures[0].id);
    std::ranges::sort(frame.retired);
    CHECK(frame.retired == std::vector{first, second});

    // The second picture is no longer known, so it is not retired again.
    for (std::int32_t unread = 0; unread <= KEPT_FRAMES; ++unread) {
        const FrameOps later = recorder.take();
        CHECK(std::ranges::find(later.retired, second) == later.retired.end());
    }
}

TEST_CASE("a resized recorder clips to its new size and keeps the textures it knows", "[recorder]") {
    Recorder recorder(4, 4);
    const std::vector<std::uint8_t> pixels{1, 2, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = pixels};
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    const TextureId known = recorder.take().textures.at(0).id;
    recorder.set_clip({.left = 1, .top = 1, .right = 2, .bottom = 2});

    recorder.resize(6, 3);
    CHECK(recorder.width() == 6);
    CHECK(recorder.height() == 3);
    CHECK(recorder.clip() == ClipRect{.left = 0, .top = 0, .right = 6, .bottom = 3});

    // The picture is read again with nothing sent, and a pixel past the old
    // size is in, one past the new is out.
    REQUIRE(recorder.blit({.x = 4, .y = 1, .width = 2, .height = 2, .source = image}).has_value());
    recorder.put_pixel(5, 0, 1);
    recorder.put_pixel(0, 3, 1);
    const FrameOps frame = recorder.take();
    CHECK(frame.textures.empty());
    CHECK(frame.retired.empty());
    REQUIRE(frame.ops.size() == 2);
    CHECK(std::get<Blit>(frame.ops[0]).source == known);
    CHECK(std::get<Pixels>(frame.ops[1]).pixels.size() == 1);
}

TEST_CASE("release_ids returns held and pending retired ids and clears the recorder", "[recorder]") {
    Recorder recorder(4, 4);
    CHECK(recorder.release_ids().empty());

    const std::vector<std::uint8_t> first_pixels{1, 2, 3, 4};
    const std::vector<std::uint8_t> second_pixels{5, 6, 7, 8};
    const std::vector<std::uint8_t> third_pixels{9, 10, 11, 12};
    const ImageView first_image{.width = 2, .height = 2, .stride = 2, .pixels = first_pixels};
    const ImageView second_image{.width = 2, .height = 2, .stride = 2, .pixels = second_pixels};
    const ImageView third_image{.width = 2, .height = 2, .stride = 2, .pixels = third_pixels};

    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = first_image}).has_value());
    REQUIRE(recorder.blit({.x = 2, .y = 2, .width = 2, .height = 2, .source = second_image}).has_value());
    const FrameOps first_take = recorder.take();
    REQUIRE(first_take.textures.size() == 2);
    const TextureId first = first_take.textures[0].id;
    const TextureId second = first_take.textures[1].id;

    // Retire one picture via forget(), then upload another before releasing.
    recorder.forget();
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = third_image}).has_value());
    const FrameOps next_take = recorder.take();
    REQUIRE(next_take.textures.size() == 1);
    const TextureId third = next_take.textures[0].id;
    REQUIRE(next_take.retired.size() == 2);

    // Queue a pending retirement via forget(), then add a live picture so
    // release_ids returns both pending retired and live held ids.
    const std::vector<std::uint8_t> fourth_pixels{13, 14, 15, 16};
    const ImageView fourth_image{.width = 2, .height = 2, .stride = 2, .pixels = fourth_pixels};
    recorder.forget();
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = fourth_image}).has_value());
    const std::vector<TextureId> released = recorder.release_ids();
    REQUIRE(released.size() == 2);
    CHECK(released[0] == third);
    const TextureId fourth = released[1];
    CHECK(fourth != first);
    CHECK(fourth != second);
    CHECK(fourth != third);
    CHECK(recorder.release_ids().empty());

    // After release_ids, nothing remains queued for retirement and the next
    // blit re-uploads with a new id.
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = first_image}).has_value());
    const FrameOps after = recorder.take();
    CHECK(after.retired.empty());
    REQUIRE(after.textures.size() == 1);
    CHECK(after.textures[0].id != first);
    CHECK(after.textures[0].id != second);
    CHECK(after.textures[0].id != third);
    CHECK(after.textures[0].id != fourth);
}

TEST_CASE("retire_ids queues ids for retirement and advances new uploads past them", "[recorder]") {
    Recorder recorder(4, 4);
    const std::vector<std::uint8_t> pixels{1, 2, 3, 4};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = pixels};
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    const TextureId existing = recorder.take().textures.at(0).id;

    recorder.forget();
    const std::vector<TextureId> foreign{TextureId{0}, existing, TextureId{10}};
    recorder.retire_ids(foreign);
    REQUIRE(recorder.blit({.x = 0, .y = 0, .width = 2, .height = 2, .source = image}).has_value());
    const FrameOps frame = recorder.take();
    REQUIRE(frame.textures.size() == 1);
    CHECK(std::to_underlying(frame.textures[0].id) > 10);
    CHECK(std::ranges::find(frame.retired, existing) != frame.retired.end());
    CHECK(std::ranges::find(frame.retired, TextureId{10}) != frame.retired.end());
    CHECK(std::ranges::find(frame.retired, frame.textures[0].id) == frame.retired.end());
}

TEST_CASE("each raster write answers and faults as SurfaceRaster's does", "[recorder]") {
    constexpr std::int32_t SIZE = 12;
    constexpr int RUNS = 20000;
    const BlendTable table = make_table();
    std::mt19937 random(20261103);
    const auto next = [&](std::int32_t count) {
        return static_cast<std::int32_t>(random() % static_cast<std::uint32_t>(count));
    };
    const auto pixel = [&] { return next(2) == 0 ? std::uint8_t{0} : static_cast<std::uint8_t>(next(256)); };

    for (int run = 0; run < RUNS; ++run) {
        IndexedSurface surface(SIZE, SIZE);
        SurfaceRaster raster(surface);
        Recorder recorder(SIZE, SIZE);
        std::ranges::generate(surface.bytes(), pixel);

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
        const std::int32_t mode = next(7);
        const BlitRequest request{.x = next(SIZE + 8) - 4,
                                  .y = next(SIZE + 8) - 4,
                                  .width = next(16) - 2,
                                  .height = next(16) - 2,
                                  .source = image,
                                  .source_x = next(9) - 2,
                                  .source_y = next(8) - 2,
                                  .table = next(2) == 0 ? &table : nullptr,
                                  .transform = transform(next(18) - 1, mode)};
        INFO("run " << run);

        if (next(2) == 0) {
            const auto drawn = raster.blit(request);
            const auto recorded = recorder.blit(request);
            if (mode != COLLIDE) {
                REQUIRE(drawn.has_value() == recorded.has_value());
            }
        } else {
            const SurfaceBlit blit{.source = image,
                                   .x = request.x,
                                   .y = request.y,
                                   .width = request.width,
                                   .height = request.height,
                                   .keyed = next(2) == 0};
            REQUIRE(raster.blit_surface(blit) == recorder.blit_surface(blit));
        }

        const FrameOps frame = recorder.take();
        for (const auto& op : frame.ops) {
            const ClipRect area = std::get<Blit>(op).area;
            CHECK(area.left >= clip.left);
            CHECK(area.top >= clip.top);
            CHECK(area.right <= clip.right);
            CHECK(area.bottom <= clip.bottom);
        }
    }
}
