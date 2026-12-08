// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::import_picture -- a picture the Map editor imports, as the
// editor makes a colour map of it: on a 1920 x 696 canvas, its colours cut
// to 64 and black.
//
// WA.exe stretches a picture of another size to 1920 x 696 when the player
// says so (with a filter of its imaging library's choosing; this one is
// bilinear), then cuts its colours (colour_cut.hh), sets every pixel that was
// pure black to 0, and places it on the canvas, filled with 0: centred where
// it is smaller, its middle where it is larger, the odd pixel to the right
// and bottom.
//
// WA.exe pairs the black pixels with the cut's through both pictures' bytes,
// ignoring the rows' padding, so for a width not a multiple of 4 it zeroes
// pixels away from the black ones. Here each black pixel is the one zeroed.
#pragma once

#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <cstdint>

namespace wh::assets {

// The colours an imported picture keeps besides black.
inline constexpr std::uint16_t IMPORT_COLOURS = 64;

// How a picture's size compares with the canvas, which decides the question
// WA.exe asks before it places it (dialog 300).
enum class ImportSize : std::uint8_t {
    EXACT,    // 1920 x 696: no question
    SMALLER,  // no wider and no taller, not both equal: stretch or centre
    LARGER,   // wider, or taller: shrink or crop
};

[[nodiscard]] ImportSize import_size(const RgbPicture& picture);

// What the player answered: stretch (or shrink) the picture to the canvas,
// the dialog's default; or place it as it is, centred or cropped.
enum class ImportFit : std::uint8_t {
    STRETCH,
    PLACE
};

// `picture` as the editor's colour map: 1920 x 696, a count of 65. `fit` does
// nothing to a picture of the canvas's size.
[[nodiscard]] PalettedPicture import_picture(const RgbPicture& picture, ImportFit fit);

}  // namespace wh::assets
