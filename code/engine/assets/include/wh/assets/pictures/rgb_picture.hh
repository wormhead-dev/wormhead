// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::RgbPicture -- a picture of full colours, as a picture file
// decodes before the Map editor's Import cuts it down to a palette
// (colour_cut.hh).
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <cstdint>
#include <vector>

namespace wh::assets {

struct RgbPicture {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<Rgb> pixels{};  // width * height, one row after another

    friend bool operator==(const RgbPicture&, const RgbPicture&) = default;
};

}  // namespace wh::assets
