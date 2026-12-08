// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/ids/sprite_ids.hh>
#include <wh/renderer/raster/indexed_image.hh>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

namespace wh::game {

// How WA plays a sprite of the Gfx archive.
struct StageSprite {
    // Frames a second, in 16.16.
    std::uint32_t rate = 0;
    // The frames start over after the last, or stop there.
    bool loops = false;
    // The frames run forward, then back.
    bool there_and_back = false;
    std::size_t frames = 0;
};

// The sprites the stage has, by id.
using StageSprites = std::map<ids::Sprite, StageSprite>;

// `sprite` from `gfx`, by the file the Gfx sprite table names for it. None
// for a sprite the table or the archive hasn't, or one that doesn't read or
// has no frame.
[[nodiscard]] std::optional<StageSprite> stage_sprite(const assets::DirArchive& gfx, ids::Sprite sprite);

// The least phase, 16.16 of the sprite's run, the display shows `frame` of
// `sprite` at, whichever way the sprite's registration rounds; a frame past
// the last is the last. The display runs a there-and-back sprite out over
// the first half of its phase and back over the second, so its frames lie
// in the first half.
[[nodiscard]] std::int32_t stage_phase(const StageSprite& sprite, std::size_t frame);

// A piece of land for the stage's team to stand on.
struct StageIsland {
    // In palette indices, 0 where the sky shows.
    renderer::IndexedImage picture;
    // For each column of the picture, the row of the ground's top.
    std::vector<std::int32_t> ground;
};

// An island as wide as its picture, `width` by `height`, with its ground
// about `ground` rows down, cut from the theme's art in `level`: text.img
// inside, and grass.img's turf along the top and its underside along the
// bottom, their colours added to `bank`. None without a text.img that
// reads; without a grass.img the island has bare edges.
[[nodiscard]] std::optional<StageIsland> stage_island(const assets::DirArchive& level, assets::PaletteRegistry& bank,
                                                      std::int32_t width, std::int32_t height, std::int32_t ground);

}  // namespace wh::game
