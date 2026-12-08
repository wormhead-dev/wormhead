// SPDX-License-Identifier: GPL-3.0-or-later
// The picture operations the land generator draws with, on
// wh::assets::Image (whose geometry is the game's): a blank picture, the
// clipped pixel store, the colour-keyed blit and the filled circle.
// Private to wh-assets.
#pragma once

#include <wh/assets/pictures/image.hh>

#include <cstdint>

namespace wh::assets::landgen {

// Bits 1 or 8, stride rounded up to 4, the rows zeroed. The 32 bytes of
// slack the game leaves unset are 0 here, and nothing reads them.
[[nodiscard]] Image blank_picture(std::uint8_t bits_per_pixel, std::uint16_t width, std::uint16_t height);

// Nothing outside the picture; a 1-bit pixel is set for any value but 0.
void set_pixel(Image& picture, std::int32_t x, std::int32_t y, std::uint8_t value);

// The blit with transform 1 and no lookup table: every non-0 pixel of
// `source` onto `destination` at (x, y), clipped to the destination (8-bit
// rows and other depths alike).
void blit_keyed(Image& destination, std::int32_t x, std::int32_t y, const Image& source);

// The blit with transform 3 between 8-bit pictures (its background row
// copy): every non-0 pixel of `source` onto the destination's 0 pixels
// only, clipped to the destination.
void blit_behind(Image& destination, std::int32_t x, std::int32_t y, const Image& source);

// With n = floor(sqrt(r * r + r - k * (k + 1))), rows centre - k and
// centre + k (0 <= k < radius) get the columns centre - (n - 1) .. centre +
// (n - 1), through set_pixel. WA.exe carries the root's argument in doubles;
// every value is an integer below 2^53, so the integer root is the same.
void fill_disc(Image& picture, std::uint8_t value, std::int32_t centre_x, std::int32_t centre_y, std::int32_t radius);

}  // namespace wh::assets::landgen
