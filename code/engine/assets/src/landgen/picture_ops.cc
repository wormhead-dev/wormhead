// SPDX-License-Identifier: GPL-3.0-or-later
// The picture operations the land generator draws with: a blank picture,
// the clipped pixel store, the colour-keyed blit and the filled circle.
#include <landgen/picture_ops.hh>

#include <algorithm>
#include <cstddef>

namespace wh::assets::landgen {

namespace {

// The largest n with n * n <= value.
std::int64_t integer_root(std::int64_t value) {
    std::int64_t root = 0;
    while ((root + 1) * (root + 1) <= value) {
        ++root;
    }

    return root;
}

}  // namespace

Image blank_picture(std::uint8_t bits_per_pixel, std::uint16_t width, std::uint16_t height) {
    Image picture;
    picture.bits_per_pixel = bits_per_pixel;
    picture.flags = bits_per_pixel;
    picture.width = width;
    picture.height = height;
    const std::size_t row = (static_cast<std::size_t>(bits_per_pixel) * width + 7) / 8;
    picture.stride = (row + 3) & ~std::size_t{3};
    picture.pixels.assign(picture.stride * height + IMAGE_SLACK, 0);
    return picture;
}

void set_pixel(Image& picture, std::int32_t x, std::int32_t y, std::uint8_t value) {
    if (x < 0 || y < 0 || x >= picture.width || y >= picture.height) {
        return;
    }

    const std::size_t row = static_cast<std::size_t>(y) * picture.stride;
    const auto column = static_cast<std::size_t>(x);

    if (picture.bits_per_pixel != 1) {
        picture.pixels[row + column] = value;
        return;
    }

    std::uint8_t& byte = picture.pixels[row + (column >> 3)];
    const auto bit = static_cast<std::uint8_t>(1u << (column & 7));
    byte = static_cast<std::uint8_t>(value != 0 ? byte | bit : byte & ~bit);
}

void blit_keyed(Image& destination, std::int32_t x, std::int32_t y, const Image& source) {
    const std::int32_t left = std::max(x, 0);
    const std::int32_t top = std::max(y, 0);
    const std::int32_t right = std::min(x + source.width, std::int32_t{destination.width});
    const std::int32_t bottom = std::min(y + source.height, std::int32_t{destination.height});
    for (std::int32_t row = top; row < bottom; ++row) {
        for (std::int32_t column = left; column < right; ++column) {
            if (const std::uint8_t value = source.pixel(column - x, row - y); value != 0) {
                set_pixel(destination, column, row, value);
            }
        }
    }
}

void blit_behind(Image& destination, std::int32_t x, std::int32_t y, const Image& source) {
    const std::int32_t left = std::max(x, 0);
    const std::int32_t top = std::max(y, 0);
    const std::int32_t right = std::min(x + source.width, std::int32_t{destination.width});
    const std::int32_t bottom = std::min(y + source.height, std::int32_t{destination.height});
    for (std::int32_t row = top; row < bottom; ++row) {
        for (std::int32_t column = left; column < right; ++column) {
            if (const std::uint8_t value = source.pixel(column - x, row - y);
                value != 0 && destination.pixel(column, row) == 0) {
                set_pixel(destination, column, row, value);
            }
        }
    }
}

void fill_disc(Image& picture, std::uint8_t value, std::int32_t centre_x, std::int32_t centre_y, std::int32_t radius) {
    for (std::int32_t row = 0; row < radius; ++row) {
        const std::int64_t reach = integer_root(std::int64_t{radius} * radius + radius - std::int64_t{row} * (row + 1));
        for (std::int32_t step = 0; step < reach; ++step) {
            for (const std::int32_t pixel_y : {centre_y - row, centre_y + row}) {
                set_pixel(picture, centre_x - step, pixel_y, value);
                set_pixel(picture, centre_x + step, pixel_y, value);
            }
        }
    }
}

}  // namespace wh::assets::landgen
