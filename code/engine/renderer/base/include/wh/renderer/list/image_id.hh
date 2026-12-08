// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::ImageId -- a picture a record draws: a text image (types 1 and
// 2, where WA.exe's record points at the picture itself) or a tiled background
// source (type 0xD). The number means nothing to wh-renderer's list and drain;
// the backend's resource set says what it names.
#pragma once

#include <cstdint>

namespace wh::renderer {

enum class ImageId : std::uint32_t {
};

}  // namespace wh::renderer
