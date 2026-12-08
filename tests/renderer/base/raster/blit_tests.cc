// SPDX-License-Identifier: GPL-3.0-or-later
// The picture blit (blit.hh): the sixteen rotation ids as eight orientations,
// clipping and where reading starts, the modes, the blend in groups of four at
// rotations 0 and 11, and reads past the image.
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <support/picture.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

using wh::renderer::BlendTable;
using wh::renderer::BlitAxis;
using wh::renderer::BlitFault;
using wh::renderer::BlitPlan;
using wh::renderer::BlitRequest;
using wh::renderer::BlitRule;
using wh::renderer::ClipRect;
using wh::renderer::ImageView;
using wh::renderer::IndexedImage;
using wh::renderer::IndexedSurface;
using wh::renderer::testing::picture;

namespace {

// 1 2 3
// 4 5 6
constexpr std::array<std::uint8_t, 6> NUMBERS{1, 2, 3, 4, 5, 6};
constexpr ImageView NUMBERS_IMAGE{.width = 3, .height = 2, .stride = 3, .pixels = NUMBERS};

constexpr std::int32_t KEYED = 1;

constexpr std::int32_t rotation(std::int32_t id, std::int32_t mode = KEYED) { return (id << 16) | mode; }

std::vector<std::string> blitted(std::int32_t width, std::int32_t height, std::int32_t transform,
                                 std::int32_t surface_width = 4, std::int32_t surface_height = 4) {
    IndexedSurface surface(surface_width, surface_height);
    REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                         .y = 0,
                                                         .width = width,
                                                         .height = height,
                                                         .source = NUMBERS_IMAGE,
                                                         .source_x = 0,
                                                         .source_y = 0,
                                                         .table = nullptr,
                                                         .transform = transform})
                .has_value());
    return picture(surface);
}

}  // namespace

TEST_CASE("the rotation ids pair up into eight orientations", "[blit]") {
    const std::vector<std::string> plain{"123.", "456.", "....", "...."};
    CHECK(blitted(3, 2, rotation(0)) == plain);
    CHECK(blitted(3, 2, rotation(11)) == plain);
    CHECK(blitted(3, 2, rotation(16)) == plain);
    CHECK(blitted(3, 2, rotation(-1)) == plain);

    for (const std::int32_t id : {1, 10}) {
        CHECK(blitted(3, 2, rotation(id)) == std::vector<std::string>{"321.", "654.", "....", "...."});
    }

    for (const std::int32_t id : {2, 9}) {
        CHECK(blitted(3, 2, rotation(id)) == std::vector<std::string>{"456.", "123.", "....", "...."});
    }

    for (const std::int32_t id : {3, 8}) {
        CHECK(blitted(3, 2, rotation(id)) == std::vector<std::string>{"654.", "321.", "....", "...."});
    }

    // The quarter turns and the diagonals draw into a rectangle two wide.
    for (const std::int32_t id : {4, 15}) {
        CHECK(blitted(2, 3, rotation(id)) == std::vector<std::string>{"36..", "25..", "14..", "...."});
    }

    for (const std::int32_t id : {5, 14}) {
        CHECK(blitted(2, 3, rotation(id)) == std::vector<std::string>{"63..", "52..", "41..", "...."});
    }

    for (const std::int32_t id : {6, 13}) {
        CHECK(blitted(2, 3, rotation(id)) == std::vector<std::string>{"14..", "25..", "36..", "...."});
    }

    for (const std::int32_t id : {7, 12}) {
        CHECK(blitted(2, 3, rotation(id)) == std::vector<std::string>{"41..", "52..", "63..", "...."});
    }
}

TEST_CASE("clipping cuts the rectangle and reading starts past what it cut", "[blit]") {
    IndexedSurface surface(4, 4);
    surface.set_clip({1, 1, 4, 4});
    const auto draw = [&](std::int32_t transform, std::int32_t width, std::int32_t height) {
        REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                             .y = 0,
                                                             .width = width,
                                                             .height = height,
                                                             .source = NUMBERS_IMAGE,
                                                             .source_x = 0,
                                                             .source_y = 0,
                                                             .table = nullptr,
                                                             .transform = transform})
                    .has_value());
    };
    draw(rotation(0), 3, 2);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".56.", "....", "...."});
    draw(rotation(3), 3, 2);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".21.", "....", "...."});
    draw(rotation(4), 2, 3);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".51.", ".4..", "...."});
    draw(rotation(5), 2, 3);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".21.", ".1..", "...."});
    draw(rotation(7), 2, 3);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".21.", ".3..", "...."});
    draw(rotation(1), 3, 2);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".54.", ".3..", "...."});
    draw(rotation(2), 3, 2);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".23.", ".3..", "...."});
    draw(rotation(6), 2, 3);
    CHECK(picture(surface) == std::vector<std::string>{"....", ".53.", ".6..", "...."});
}

TEST_CASE("a rectangle outside the clip rectangle, or empty, draws nothing", "[blit]") {
    IndexedSurface surface(4, 4);
    const auto request = [](std::int32_t x, std::int32_t y, std::int32_t width, std::int32_t height) {
        return BlitRequest{.x = x,
                           .y = y,
                           .width = width,
                           .height = height,
                           .source = NUMBERS_IMAGE,
                           .source_x = 0,
                           .source_y = 0,
                           .table = nullptr,
                           .transform = rotation(0)};
    };

    for (const BlitRequest& outside : {request(4, 0, 3, 2), request(-3, 0, 3, 2), request(0, 4, 3, 2),
                                       request(0, -2, 3, 2), request(0, 0, 0, 2), request(0, 0, 3, 0)}) {
        REQUIRE(wh::renderer::blit_rect(surface, outside).has_value());
    }

    surface.set_clip({2, 2, 2, 4});
    REQUIRE(wh::renderer::blit_rect(surface, request(0, 0, 3, 3)).has_value());
    surface.set_clip({0, 2, 4, 2});
    REQUIRE(wh::renderer::blit_rect(surface, request(0, 0, 3, 3)).has_value());
    CHECK(picture(surface) == std::vector<std::string>{"....", "....", "....", "...."});
}

TEST_CASE("index 0 is transparent when keyed and drawn when copied", "[blit]") {
    const std::vector<std::uint8_t> holes{7, 0, 7, 0};
    const ImageView image{.width = 2, .height = 2, .stride = 2, .pixels = holes};

    for (const std::int32_t mode : {0, 1}) {
        IndexedSurface surface(2, 2);
        surface.fill_run(0, 0, 2, 9);
        surface.fill_run(0, 1, 2, 9);
        REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                             .y = 0,
                                                             .width = 2,
                                                             .height = 2,
                                                             .source = image,
                                                             .source_x = 0,
                                                             .source_y = 0,
                                                             .table = nullptr,
                                                             .transform = mode})
                    .has_value());
        CHECK(picture(surface) ==
              (mode == 0 ? std::vector<std::string>{"7.", "7."} : std::vector<std::string>{"79", "79"}));
    }
}

TEST_CASE("a copy ignores the rotation but starts where it says", "[blit]") {
    IndexedSurface surface(4, 4);
    surface.set_clip({0, 0, 2, 2});
    // Mirrored with its right column clipped: reading starts a column in, forward.
    REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                         .y = 0,
                                                         .width = 3,
                                                         .height = 2,
                                                         .source = NUMBERS_IMAGE,
                                                         .source_x = 0,
                                                         .source_y = 0,
                                                         .table = nullptr,
                                                         .transform = rotation(1, 0)})
                .has_value());
    CHECK(picture(surface) == std::vector<std::string>{"23..", "56..", "....", "...."});
}

TEST_CASE("modes 2, 3 and 4 draw by what is under them, 5 and up draw nothing", "[blit]") {
    const std::vector<std::uint8_t> source{3, 3, 0, 3};
    const ImageView image{.width = 4, .height = 1, .stride = 4, .pixels = source};
    const auto drawn = [&](std::int32_t mode) {
        IndexedSurface surface(4, 1);
        surface.put_pixel(0, 0, 8);
        surface.put_pixel(2, 0, 8);
        REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                             .y = 0,
                                                             .width = 4,
                                                             .height = 1,
                                                             .source = image,
                                                             .source_x = 0,
                                                             .source_y = 0,
                                                             .table = nullptr,
                                                             .transform = rotation(5, mode)})
                    .has_value());
        return picture(surface).front();
    };
    CHECK(drawn(2) == "3.8.");
    CHECK(drawn(3) == "8383");
    CHECK(drawn(4) == "..8.");
    CHECK(drawn(5) == "8.8.");
    CHECK(drawn(0xFFFF) == "8.8.");
}

namespace {

BlendTable numbered_table() {
    BlendTable table{};

    for (std::size_t destination = 0; destination < 256; ++destination) {
        for (std::size_t source = 0; source < 256; ++source) {
            table[(destination << 8U) + source] = static_cast<std::uint8_t>((destination * 10) + source + 1);
        }
    }

    return table;
}

}  // namespace

TEST_CASE("at rotations 0 and 11 a table blends whole groups of four", "[blit]") {
    static const BlendTable TABLE = numbered_table();
    const std::vector<std::uint8_t> source{3, 0, 0, 0, 5, 0, 0, 0, 0, 0, 0, 7};
    const ImageView image{.width = 6, .height = 2, .stride = 6, .pixels = source};

    for (const std::int32_t id : {0, 11, 1}) {
        IndexedSurface surface(6, 2);
        surface.fill_run(0, 0, 6, 2);
        surface.fill_run(0, 1, 6, 2);
        REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                             .y = 0,
                                                             .width = 6,
                                                             .height = 2,
                                                             .source = image,
                                                             .source_x = 0,
                                                             .source_y = 0,
                                                             .table = &TABLE,
                                                             .transform = rotation(id)})
                    .has_value());
        std::vector<int> row0;
        std::vector<int> row1;

        for (std::int32_t x = 0; x < 6; ++x) {
            row0.push_back(surface.at(x, 0));
            row1.push_back(surface.at(x, 1));
        }

        if (id == 1) {
            // Mirrored: one pixel at a time, index 0 left alone.
            CHECK(row0 == std::vector<int>{2, 26, 2, 2, 2, 24});
            CHECK(row1 == std::vector<int>{28, 2, 2, 2, 2, 2});
        } else {
            // The first group has a pixel: all four lanes are blended, the
            // empty ones with source 0. The last two columns go one by one.
            CHECK(row0 == std::vector<int>{24, 21, 21, 21, 26, 2});
            CHECK(row1 == std::vector<int>{2, 2, 2, 2, 2, 28});
        }
    }
}

TEST_CASE("reading past the image's rows is a fault", "[blit]") {
    static const BlendTable TABLE = numbered_table();
    const std::vector<std::uint8_t> five{1, 2, 3, 4, 5};
    const ImageView image{.width = 5, .height = 1, .stride = 5, .pixels = five};
    const auto blit = [&](std::int32_t source_x, std::int32_t width, const BlendTable* blend, std::int32_t transform) {
        IndexedSurface surface(8, 2);
        return wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                            .y = 0,
                                                            .width = width,
                                                            .height = 1,
                                                            .source = image,
                                                            .source_x = source_x,
                                                            .source_y = 0,
                                                            .table = blend,
                                                            .transform = transform});
    };
    const auto outside = std::unexpected(BlitFault::SOURCE_OUTSIDE);
    CHECK(blit(2, 4, nullptr, rotation(0, 0)) == outside);
    CHECK(blit(2, 4, nullptr, rotation(0)) == outside);
    CHECK(blit(2, 4, nullptr, rotation(0, 2)) == outside);
    CHECK(blit(2, 4, &TABLE, rotation(0)) == outside);  // in a group
    CHECK(blit(0, 6, &TABLE, rotation(0)) == outside);  // in the last columns
    CHECK(blit(0, 5, &TABLE, rotation(0)).has_value());
    // Mode 5 reads the image only under the surface's drawn pixels, and stops
    // at the first drawn pixel of the image there.
    const auto test = [&](std::int32_t source_x, std::int32_t width, std::int32_t drawn_at) {
        IndexedSurface surface(8, 2);

        if (drawn_at >= 0) {
            surface.put_pixel(drawn_at, 0, 8);
        }

        return wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                            .y = 0,
                                                            .width = width,
                                                            .height = 1,
                                                            .source = image,
                                                            .source_x = source_x,
                                                            .source_y = 0,
                                                            .table = nullptr,
                                                            .transform = rotation(0, 5)});
    };
    CHECK(test(2, 4, -1).has_value());  // nothing drawn under the picture: nothing read
    CHECK(test(2, 4, 3) == outside);    // under the drawn pixel the picture is past its row
    CHECK(test(2, 4, 0).has_value());   // the first drawn pixel touches: reading stops
    const std::vector<std::uint8_t> blank{0, 0, 0, 0, 0};
    IndexedSurface beyond(8, 2);
    beyond.put_pixel(0, 0, 8);
    beyond.put_pixel(6, 0, 8);
    CHECK(wh::renderer::blit_rect(beyond, BlitRequest{.x = 0,
                                                      .y = 0,
                                                      .width = 7,
                                                      .height = 1,
                                                      .source = {.width = 5, .height = 1, .stride = 5, .pixels = blank},
                                                      .source_x = 0,
                                                      .source_y = 0,
                                                      .table = nullptr,
                                                      .transform = rotation(0, 5)}) == outside);
    // A second row the image does not have.
    IndexedSurface surface(8, 2);
    CHECK(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                       .y = 0,
                                                       .width = 1,
                                                       .height = 2,
                                                       .source = image,
                                                       .source_x = 0,
                                                       .source_y = 0,
                                                       .table = nullptr,
                                                       .transform = rotation(0)}) == outside);
}

TEST_CASE("the padding past a row's width can be read", "[blit]") {
    const std::vector<std::uint8_t> padded{1, 2, 0, 0, 3, 4, 0, 0};
    const ImageView image{.width = 2, .height = 2, .stride = 4, .pixels = padded};
    IndexedSurface surface(4, 2);
    REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                         .y = 0,
                                                         .width = 4,
                                                         .height = 2,
                                                         .source = image,
                                                         .source_x = 0,
                                                         .source_y = 0,
                                                         .table = nullptr,
                                                         .transform = rotation(0, 0)})
                .has_value());
    CHECK(picture(surface) == std::vector<std::string>{"12..", "34.."});
    CHECK_FALSE(ImageView{.width = 2, .height = 2, .stride = 4, .pixels = std::span(padded).first(6)}.at(3, 1));
    CHECK_FALSE(image.at(-1, 0));
    CHECK_FALSE(image.at(0, -1));
    CHECK_FALSE(image.at(0, 2));
    CHECK(image.at(3, 1) == 0);
}

TEST_CASE("a mirrored keyed row leaves the surface under its zeros", "[blit]") {
    const std::vector<std::uint8_t> row{1, 0, 3};
    const ImageView image{.width = 3, .height = 1, .stride = 3, .pixels = row};
    IndexedSurface surface(3, 1);
    surface.fill_run(0, 0, 3, 7);
    REQUIRE(wh::renderer::blit_rect(surface, BlitRequest{.x = 0,
                                                         .y = 0,
                                                         .width = 3,
                                                         .height = 1,
                                                         .source = image,
                                                         .source_x = 0,
                                                         .source_y = 0,
                                                         .table = nullptr,
                                                         .transform = rotation(1)})
                .has_value());
    CHECK(picture(surface) == std::vector<std::string>{"371"});
}

namespace {

// A repeatable stream of small numbers (a linear congruential generator).
class Numbers {
public:
    std::int32_t below(std::int32_t count) {
        state_ = (state_ * 1664525U) + 1013904223U;
        return static_cast<std::int32_t>((state_ >> 8U) % static_cast<std::uint32_t>(count));
    }

private:
    std::uint32_t state_ = 20261016;
};

// A plan carried out by hand: each pixel of the area, row by row up to
// `written`, from the picture at the plan's origin and steps, by its rule.
void carry_out(IndexedSurface& surface, const BlitPlan& plan, const BlitRequest& request) {
    const std::int32_t columns = plan.area.right - plan.area.left;
    const std::int32_t rows = plan.area.bottom - plan.area.top;
    const auto step = [&](const BlitAxis& axis, std::int32_t i, std::int32_t j) {
        const std::int32_t count = axis.from_rows ? rows : columns;
        const std::int32_t index = axis.from_rows ? j : i;
        return axis.backward ? count - 1 - index : index;
    };
    const auto read = [&](std::int32_t i, std::int32_t j) {
        return request.source.at(plan.origin_x + step(plan.read_x, i, j), plan.origin_y + step(plan.read_y, i, j))
            .value();
    };
    const std::int64_t written = plan.written.value_or(std::int64_t{columns} * rows);
    const std::int32_t grouped = plan.rule == BlitRule::GROUPED ? columns - (columns % 4) : 0;
    for (std::int64_t order = 0; order < written; ++order) {
        const auto i = static_cast<std::int32_t>(order % columns);
        const auto j = static_cast<std::int32_t>(order / columns);
        std::uint8_t& drawn = surface.row(plan.area.left + i, plan.area.top + j, 1)[0];
        const std::uint8_t pixel = read(i, j);
        const auto blended = [&] {
            return request.table != nullptr ? (*request.table)[(std::size_t{drawn} << 8U) + pixel] : pixel;
        };
        const std::int32_t first = i - (i % 4);

        if (plan.rule == BlitRule::COPY) {
            drawn = pixel;
        } else if (i < grouped &&
                   (read(first, j) | read(first + 1, j) | read(first + 2, j) | read(first + 3, j)) != 0) {
            drawn = blended();
        } else if (i < grouped || pixel == 0) {
            continue;
        } else if (plan.rule == BlitRule::KEYED || plan.rule == BlitRule::GROUPED) {
            drawn = blended();
        } else if (plan.rule == BlitRule::CLEAR) {
            drawn = 0;
        } else if ((plan.rule == BlitRule::OVER_OPAQUE) == (drawn != 0)) {
            drawn = pixel;
        }
    }
}

}  // namespace

TEST_CASE("a blit's plan says what it writes and where it faults", "[blit]") {
    Numbers chosen;
    BlendTable table{};
    for (std::size_t index = 0; index < table.size(); ++index) {
        table.at(index) = static_cast<std::uint8_t>((index * 7) ^ (index >> 8U));
    }

    constexpr std::int32_t WIDTH = 10;
    constexpr std::int32_t HEIGHT = 8;
    constexpr int RUNS = 40000;

    for (int run = 0; run < RUNS; ++run) {
        IndexedSurface through_blit(WIDTH, HEIGHT);
        IndexedSurface by_plan(WIDTH, HEIGHT);

        for (std::int32_t y = 0; y < HEIGHT; ++y) {
            for (std::int32_t x = 0; x < WIDTH; ++x) {
                const auto value = static_cast<std::uint8_t>(chosen.below(2) == 0 ? 0 : chosen.below(256));
                through_blit.row(x, y, 1)[0] = value;
                by_plan.row(x, y, 1)[0] = value;
            }
        }

        const ClipRect clip{.left = chosen.below(3),
                            .top = chosen.below(3),
                            .right = WIDTH - chosen.below(3),
                            .bottom = HEIGHT - chosen.below(3)};
        through_blit.set_clip(clip);
        // A picture with zeros, whose bytes may stop short of its last row.
        const std::int32_t picture_width = chosen.below(8);
        const std::int32_t picture_height = chosen.below(6);
        const std::int32_t stride = picture_width + chosen.below(3);
        IndexedImage image{.width = picture_width, .height = picture_height, .stride = stride, .pixels = {}};
        image.pixels.resize(static_cast<std::size_t>(stride) * static_cast<std::size_t>(picture_height));
        const std::int32_t zeros = chosen.below(5);
        std::ranges::generate(image.pixels, [&] {
            return static_cast<std::uint8_t>(chosen.below(4) < zeros ? 0 : 1 + chosen.below(255));
        });
        image.pixels.resize(image.pixels.size() -
                            std::min<std::size_t>(chosen.below(4) == 0 ? 2 : 0, image.pixels.size()));
        const BlitRequest request{.x = chosen.below(16) - 4,
                                  .y = chosen.below(14) - 4,
                                  .width = chosen.below(14) - 3,
                                  .height = chosen.below(12) - 3,
                                  .source = image.view(),
                                  .source_x = chosen.below(6) - 2,
                                  .source_y = chosen.below(5) - 2,
                                  .table = chosen.below(2) == 0 ? &table : nullptr,
                                  .transform = ((chosen.below(18) - 1) << 16) | chosen.below(7)};
        INFO("run " << run);
        const std::optional<BlitPlan> plan = wh::renderer::plan_blit(clip, request);
        const auto result = wh::renderer::blit_rect(through_blit, request);

        if ((request.transform & 0xFFFF) >= 5) {
            // Mode 5 tests for a touch and 6 does nothing: neither writes.
            CHECK_FALSE(plan.has_value());
            continue;
        }

        CHECK(result.has_value() == !(plan && plan->written));

        if (plan) {
            carry_out(by_plan, *plan, request);
        }

        REQUIRE(std::ranges::equal(through_blit.pixels(), by_plan.pixels()));
    }
}
