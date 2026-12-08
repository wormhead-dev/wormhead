// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's clipped rectangle, row and column fills.
#include <wh/renderer/raster/clipped.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <string>
#include <tuple>
#include <vector>

using wh::renderer::ClipRect;
using wh::renderer::IndexedSurface;

namespace {

constexpr std::int32_t SIZE = 6;
constexpr std::int32_t COLOUR = 7;

// A 6 x 6 surface clipped to [1, 5) x [1, 5), its pixels as rows of digits.
struct Fixture {
    IndexedSurface surface{SIZE, SIZE};

    Fixture() { surface.set_clip({1, 1, 5, 5}); }

    [[nodiscard]] std::vector<std::string> rows() const {
        std::vector<std::string> out;

        for (std::int32_t y = 0; y < SIZE; ++y) {
            std::string row;

            for (std::int32_t x = 0; x < SIZE; ++x) {
                row.push_back(static_cast<char>('0' + surface.at(x, y)));
            }

            out.push_back(row);
        }

        return out;
    }
};

std::vector<std::string> blank() { return {SIZE, std::string(SIZE, '0')}; }

}  // namespace

TEST_CASE("a clipped rectangle fills what of it lies in the clip", "[clipped]") {
    Fixture fixture;
    wh::renderer::fill_rect_clipped(fixture.surface, 0, 2, 3, 9, COLOUR);
    CHECK(fixture.rows() == std::vector<std::string>{"000000", "000000", "077000", "077000", "077000", "000000"});
}

TEST_CASE("a rectangle empty or outside the clip draws nothing", "[clipped]") {
    for (const ClipRect& rectangle : {ClipRect{3, 1, 3, 4}, ClipRect{1, 3, 4, 3}, ClipRect{5, 1, 6, 4},
                                      ClipRect{1, 5, 4, 6}, ClipRect{0, 1, 1, 4}, ClipRect{1, 0, 4, 1}}) {
        Fixture fixture;
        wh::renderer::fill_rect_clipped(fixture.surface, rectangle.left, rectangle.top, rectangle.right,
                                        rectangle.bottom, COLOUR);
        CHECK(fixture.rows() == blank());
    }
}

TEST_CASE("a clipped row fills what of it lies in the clip", "[clipped]") {
    Fixture fixture;
    wh::renderer::fill_row_clipped(fixture.surface, 0, 9, 2, COLOUR);
    CHECK(fixture.rows() == std::vector<std::string>{"000000", "000000", "077770", "000000", "000000", "000000"});

    for (const auto& [left, right, y] :
         {std::tuple{3, 3, 2}, std::tuple{1, 4, 0}, std::tuple{1, 4, 5}, std::tuple{5, 6, 3}, std::tuple{0, 1, 3}}) {
        Fixture empty;
        wh::renderer::fill_row_clipped(empty.surface, left, right, y, COLOUR);
        CHECK(empty.rows() == blank());
    }
}

TEST_CASE("a clipped column fills what of it lies in the clip", "[clipped]") {
    Fixture fixture;
    wh::renderer::fill_column_clipped(fixture.surface, 3, 0, 9, COLOUR);
    CHECK(fixture.rows() == std::vector<std::string>{"000000", "000700", "000700", "000700", "000700", "000000"});

    for (const auto& [x, top, bottom] :
         {std::tuple{3, 2, 2}, std::tuple{0, 1, 4}, std::tuple{5, 1, 4}, std::tuple{3, 5, 6}, std::tuple{3, 0, 1}}) {
        Fixture empty;
        wh::renderer::fill_column_clipped(empty.surface, x, top, bottom, COLOUR);
        CHECK(empty.rows() == blank());
    }
}
