// SPDX-License-Identifier: GPL-3.0-or-later
// How many pixels a picture file's header says it has, read before
// SDL_image decodes it, so that a small file claiming a huge picture is
// refused without the memory the picture would take.
#pragma once

#include <wh/sdl/files/picture_file.hh>

#include <cstdint>
#include <optional>
#include <span>

namespace wh::sdl {

// The width times the height `bytes`' header gives, for the format SDL_image
// reads it as: a TGA when `type` is TGA, as SDL_image tries the magicless TGA
// first; otherwise by its own first bytes, a BMP, a JPG, a PCX or a PNG,
// whatever `type` says. None for a header of none of those, an icon's among
// them though SDL_image's BMP reader takes icons, or for one cut short or
// without a size.
[[nodiscard]] std::optional<std::uint64_t> header_pixels(std::span<const std::uint8_t> bytes, PictureType type);

}  // namespace wh::sdl
