// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/pictures/image.hh>
#include <wh/renderer/raster/image_view.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>

namespace renderer = wh::renderer;

TEST_CASE("a loaded picture's view is its rows, without the bytes kept after them", "[raster]") {
    constexpr std::uint16_t WIDTH = 3;
    constexpr std::uint16_t HEIGHT = 2;
    constexpr std::size_t STRIDE = 4;
    // The bytes WA keeps after a picture's rows.
    constexpr std::size_t SLACK = 5;
    constexpr std::uint8_t COLOUR = 7;

    wh::assets::Image image;
    image.bits_per_pixel = 8;
    image.width = WIDTH;
    image.height = HEIGHT;
    image.stride = STRIDE;
    image.pixels.assign((STRIDE * HEIGHT) + SLACK, COLOUR);

    const renderer::ImageView view = renderer::view_of(image);
    CHECK(view.width == WIDTH);
    CHECK(view.height == HEIGHT);
    CHECK(view.stride == STRIDE);
    CHECK(view.pixels.size() == STRIDE * HEIGHT);
    CHECK(view.at(WIDTH - 1, HEIGHT - 1) == COLOUR);
    CHECK_FALSE(view.at(0, HEIGHT).has_value());
}
