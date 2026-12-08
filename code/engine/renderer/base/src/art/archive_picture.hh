// SPDX-License-Identifier: GPL-3.0-or-later
// The art loaders' shared reader of an archive's .img pictures.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <optional>
#include <string_view>

namespace wh::renderer {

// A picture of the archive, its colours into `bank`; nothing when it is missing
// or does not read.
[[nodiscard]] std::optional<assets::Image> load_picture(const assets::DirArchive& archive, std::string_view name,
                                                        assets::PaletteRegistry& bank);

}  // namespace wh::renderer
