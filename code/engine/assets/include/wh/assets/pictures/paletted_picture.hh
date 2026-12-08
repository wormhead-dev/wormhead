// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::PalettedPicture -- a picture of one byte per pixel and its
// palette, as the Map editor holds a colour map it loads from a file other
// than a .PNG: read_cus (map.hh), read_editor_img and read_editor_dat
// (editor_picture.hh) give one.
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstdint>
#include <vector>

namespace wh::assets {

struct PalettedPicture {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::array<Rgb, 256> palette{};  // entry 0 black (transparent)
    // The palette's entries. An .img's or a .dat's covers every pixel; a
    // .cus's is 65, whatever its pixels hold.
    std::uint16_t palette_count = 0;
    std::vector<std::uint8_t> pixels{};  // width * height, one row after another

    friend bool operator==(const PalettedPicture&, const PalettedPicture&) = default;
};

}  // namespace wh::assets
