// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::cut_colours -- a picture of full colours cut down to a palette,
// as the Map editor cuts an imported picture and a colour map of too many
// colours.
//
// WA.exe makes both cuts with an optimised palette whose entry 0 is a fixed
// black, and Floyd-Steinberg dithering, through an imaging library whose
// palette and dithering are its own. This is WORMHEAD's: a median cut of the
// picture's colours but black, weighted by how many pixels have each, then
// Floyd-Steinberg dithering left to right, row by row, onto those colours and
// black. Every step is integer arithmetic, so the result is the same
// everywhere.
#pragma once

#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb_picture.hh>

#include <cstdint>

namespace wh::assets {

// The most colours a cut gives besides black: the palette's 256 entries
// less entry 0.
inline constexpr std::uint16_t MOST_CUT_COLOURS = 255;

struct ColourCutOptions {
    // The colours besides black, 1 to MOST_CUT_COLOURS. Import keeps 64.
    std::uint16_t colours = 64;
    bool dither = true;
};

// `picture` with a palette of entry 0 black, then up to `options.colours`
// colours; the count is the colours used + 1. Fewer colours than asked give
// each its own entry. A pixel may become black, at entry 0, wherever black is
// nearest. A picture whose pixels don't fill its width and height gives no
// pixels and only black.
[[nodiscard]] PalettedPicture cut_colours(const RgbPicture& picture, const ColourCutOptions& options = {});

// The colours a colour map keeps when the Map editor uses or saves it: 112
// and black.
inline constexpr std::uint16_t MOST_MAP_COLOURS = 113;

// A colour map of more than MOST_MAP_COLOURS colours cut to 112 and black, as
// WA.exe does when the editor uses or saves it. The count is
// MOST_MAP_COLOURS. A pixel at entry 0, transparent, stays there. When the
// cut's entry 1 comes out black too, a pixel of land the cut made 0 becomes
// 1, as WA.exe rewrites the pixels from the land it saved before the cut.
[[nodiscard]] PalettedPicture cut_map_colours(const PalettedPicture& picture);

}  // namespace wh::assets
