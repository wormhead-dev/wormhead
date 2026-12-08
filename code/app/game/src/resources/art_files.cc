// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/art_files.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/maps/land.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/text/hud_fonts.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::game {

namespace {

// WA shows a match from Gfx0.dir, in its standard colours.
constexpr match_setup::GfxArchive ARCHIVE = match_setup::GfxArchive::GFX0;
// The fonts that have an extension file.
constexpr std::uint8_t FIRST_EXTENDED_FONT = 1;
constexpr std::uint8_t LAST_EXTENDED_FONT = 23;

std::string_view in_words(assets::LandError error) {
    switch (error) {
    case assets::LandError::TRUNCATED_HEADER:
        return "its header is cut short";
    case assets::LandError::TOO_MANY_SPAWN_POINTS:
        return "it has too many spawn points";
    case assets::LandError::ART_UNREADABLE:
        return "its picture doesn't read";
    case assets::LandError::COLLISION_UNREADABLE:
    case assets::LandError::MASK_UNREADABLE:
        return "a mask of it doesn't read";
    case assets::LandError::TRUNCATED_DIRECTORY:
        break;
    }

    return "it is cut short";
}

}  // namespace

ArtFiles::ArtFiles(assets::DirArchive&& gfx, assets::DirArchive&& water, std::optional<assets::DirArchive>&& level,
                   std::vector<std::uint8_t>&& land_dat, std::vector<Extension>&& extensions)
    : gfx_(std::move(gfx))
    , water_(std::move(water))
    , level_(std::move(level))
    , land_dat_(std::move(land_dat))
    , extensions_(std::move(extensions)) {
    for (const Extension& extension : extensions_) {
        named_.push_back({.path = extension.path, .bytes = extension.bytes});
    }
}

std::expected<ArtFiles, std::string> ArtFiles::open(const filesystem::GameFolder& folder,
                                                    std::vector<std::uint8_t>&& land_dat) {
    const std::string_view gfx_path = match_setup::gfx_archive_path(ARCHIVE);
    auto gfx = match_setup::open_archive(folder, gfx_path);
    if (!gfx) {
        return std::unexpected(std::format("{} doesn't open", gfx_path));
    }

    auto water = match_setup::open_archive(folder, match_setup::WATER_ARCHIVE_PATH);
    if (!water) {
        return std::unexpected(std::format("{} doesn't open", match_setup::WATER_ARCHIVE_PATH));
    }

    // Only for the theme's folder: the art reads the land's colours again.
    assets::PaletteRegistry colours(0, std::numeric_limits<std::uint8_t>::max());
    const auto land = assets::read_land(land_dat, colours);
    if (!land) {
        return std::unexpected(std::format("the land doesn't read: {}", in_words(land.error().error)));
    }

    auto level = match_setup::open_archive(folder, land->theme_directory + "\\Level.dir");

    // Several fonts share a face, so a file is read once.
    std::vector<Extension> extensions;
    for (std::uint8_t font = FIRST_EXTENDED_FONT; font <= LAST_EXTENDED_FONT; ++font) {
        const auto path = assets::hud_font_extension_file(font);
        if (!path || std::ranges::contains(extensions, *path, &Extension::path)) {
            continue;
        }

        if (auto bytes = folder.read(*path)) {
            extensions.push_back({.path = *path, .bytes = std::move(*bytes)});
        }
    }

    return ArtFiles(std::move(*gfx), std::move(*water), std::move(level), std::move(land_dat), std::move(extensions));
}

renderer::MatchArtFiles ArtFiles::files(std::span<const renderer::TeamPictures> teams) const {
    return {.gfx = gfx_,
            .numbered = true,
            .water = water_,
            .level = level_ ? &*level_ : nullptr,
            .land_dat = land_dat_,
            .files = named_,
            .teams = teams};
}

}  // namespace wh::game
