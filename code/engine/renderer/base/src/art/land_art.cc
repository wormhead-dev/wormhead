// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/land_art.hh>

#include <art/archive_picture.hh>

#include <wh/math/wrapping.hh>

#include <algorithm>
#include <cstddef>
#include <string_view>
#include <utility>

namespace wh::renderer {

namespace {

constexpr std::int32_t WHOLE = 100;
constexpr std::size_t USED_FOR_LEVEL_ART = 0x40;
constexpr std::uint16_t TILE_SIZE = 256;
constexpr std::uint8_t TRANSPARENT = 0xFB;
constexpr std::int32_t GRASS_SAMPLE_X = 128;

// A clipped fill over the rows from `top` down: every byte of them 0.
void clear_rows(assets::Image& picture, std::int32_t top) {
    const std::int32_t first = std::clamp<std::int32_t>(top, 0, picture.height);
    const auto from = static_cast<std::ptrdiff_t>(static_cast<std::size_t>(first) * picture.stride);
    const auto to = static_cast<std::ptrdiff_t>(static_cast<std::size_t>(picture.height) * picture.stride);
    std::fill(picture.pixels.begin() + from, picture.pixels.begin() + to, std::uint8_t{0});
}

assets::Image blank_tile() {
    assets::Image tile;
    tile.bits_per_pixel = 8;
    tile.width = TILE_SIZE;
    tile.height = TILE_SIZE;
    tile.stride = TILE_SIZE;
    tile.pixels.assign(static_cast<std::size_t>(TILE_SIZE) * TILE_SIZE, 0);
    return tile;
}

}  // namespace

// The landscape's art, as a match loads it.
std::expected<LandArt, LandArtError> load_land_art(std::span<const std::uint8_t> land_dat,
                                                   const assets::DirArchive* level, assets::PaletteRegistry& bank,
                                                   const LandArtSettings& settings) {
    auto read = assets::read_land(land_dat, bank);
    if (!read) {
        return std::unexpected(LandArtError::LAND_UNREADABLE);
    }

    LandArt art{.land = std::move(*read)};
    assets::Land& land = art.land;
    const std::int32_t height = land.art.height;
    // The game's subtract and multiply wrap on a percent past the word;
    // clear_rows clamps the row.
    const std::int32_t water_line =
        math::wrapping_mul(height, math::wrapping_sub(WHOLE, static_cast<std::int32_t>(land.water_bottom_percent))) /
        WHOLE;
    clear_rows(land.art, water_line);

    if (land.collision) {
        clear_rows(*land.collision, water_line);
    }

    if (land.mask) {
        clear_rows(*land.mask, water_line);
    }

    if (land.theme_art_flag != 0 || bank.added().size() <= USED_FOR_LEVEL_ART) {
        if (level == nullptr) {
            return std::unexpected(LandArtError::LEVEL_ARCHIVE_MISSING);
        }

        auto soil = load_picture(*level, "soil.img", bank);
        const auto grass = load_picture(*level, "grass.img", bank);
        if (!soil || !grass) {
            return std::unexpected(LandArtError::SOIL_MISSING);
        }

        art.level_art = true;
        art.tile = std::move(*soil);
        art.fill_index = grass->pixel(GRASS_SAMPLE_X, 0);
    } else {
        art.tile = blank_tile();
        art.fill_index = settings.ui_fill;
        art.edge_index = settings.secondary_edge;
    }

    // Without the secondary layers, the tile's empty pixels become 0xFB for a
    // local build of 560..1130.
    if (settings.local_build_560_to_1130) {
        std::ranges::replace(art.tile.pixels, std::uint8_t{0}, TRANSPARENT);
    }

    return art;
}

}  // namespace wh::renderer
