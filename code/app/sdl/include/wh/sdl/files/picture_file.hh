// SPDX-License-Identifier: GPL-3.0-or-later
// A picture file read through SDL_image, as the Map editor's Import reads
// one: a BMP, JPG, PCX or TGA, decoded to 8-bit red, green and blue.
#pragma once

#include <cstdint>
#include <expected>
#include <span>
#include <string>
#include <vector>

namespace wh::sdl {

enum class PictureType : std::uint8_t {
    BMP,
    JPG,
    PCX,
    TGA
};

// The most pixels a picture file may have: as many as a map's PNG
// (assets::DEFAULT_MAX_MAP_PIXELS).
inline constexpr std::uint64_t MOST_PICTURE_FILE_PIXELS = 0x10000000;

struct PictureFile {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Red, green and blue for each pixel, one row after another; alpha is
    // dropped.
    std::vector<std::uint8_t> rgb{};

    friend bool operator==(const PictureFile&, const PictureFile&) = default;
};

// `bytes` read as `type`, or SDL_image's reason why not. SDL_image may read
// a file as what its own bytes say it is instead. A file is refused before it
// is decoded when its header gives no size, or claims more than
// MOST_PICTURE_FILE_PIXELS.
[[nodiscard]] std::expected<PictureFile, std::string> read_picture_file(std::span<const std::uint8_t> bytes,
                                                                        PictureType type);

}  // namespace wh::sdl
