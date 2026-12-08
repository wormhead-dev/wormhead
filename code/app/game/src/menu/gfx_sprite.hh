// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/ids/sprite_ids.hh>

#include <optional>

namespace wh::game {

// A sprite of the Gfx archive read on its own, and the colours it brought,
// handed out from index 1.
struct GfxSprite {
    assets::Sprite sprite;
    assets::PaletteRegistry colours;
};

// `sprite` from `gfx`, by the file the Gfx sprite table names for it. None
// for a sprite the table or the archive hasn't, or one that doesn't read or
// has no frame.
[[nodiscard]] std::optional<GfxSprite> gfx_sprite(const assets::DirArchive& gfx, ids::Sprite sprite);

}  // namespace wh::game
