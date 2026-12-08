// SPDX-License-Identifier: GPL-3.0-or-later
// What the generator loads from a theme's Level.dir before it runs: the
// texture, the soil and grass, the bridge pictures. Private to wh-assets.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::assets::landgen {

[[nodiscard]] LandBuildFailure build_failure(LandBuildError error, std::string detail = {});

// A picture by name: nothing when the record is not there, as WA.exe's
// null; the picture's colours go into `registry`.
[[nodiscard]] std::expected<std::optional<Image>, LandBuildFailure> load_picture(const DirArchive& level,
                                                                                 std::string_view name,
                                                                                 PaletteRegistry& registry);

// The soil (never read again, but its colours stay in the registry), the
// grass and, with a quota, the three bridge pictures, in WA.exe's order.
struct ThemeArt {
    std::optional<Image> soil;
    std::optional<Image> grass;
    std::optional<Image> bridge_left;
    std::optional<Image> bridge;
    std::optional<Image> bridge_right;
};

// The theme's soil and grass when the quota is not 0 or the registry holds
// at most 65 colours, otherwise a blank 256 x 256 soil and a 136 x 16 grass
// whose only pixel is index 1 at (128, 0).
[[nodiscard]] std::expected<ThemeArt, LandBuildFailure> load_theme_art(const DirArchive& level, std::uint16_t quota,
                                                                       PaletteRegistry& registry);

}  // namespace wh::assets::landgen
