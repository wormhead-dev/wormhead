// SPDX-License-Identifier: GPL-3.0-or-later
#include <menu/gfx_sprite.hh>

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/ids/sprite_ids.hh>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <utility>

namespace wh::game {

namespace {

// A sprite's colours take indices 1 up: 0 is where nothing is drawn.
constexpr std::uint8_t FIRST_COLOUR = 1;
constexpr std::uint8_t LAST_COLOUR = 255;

}  // namespace

std::optional<GfxSprite> gfx_sprite(const assets::DirArchive& gfx, ids::Sprite sprite) {
    const auto entries = assets::gfx_sprites();
    const auto listed = std::ranges::find(entries, std::to_underlying(sprite), &assets::SpriteTableEntry::id);
    if (listed == entries.end()) {
        return std::nullopt;
    }

    const auto entry = assets::find_sprite(gfx, *listed);
    if (!entry) {
        return std::nullopt;
    }

    const auto record = gfx.record(*entry);
    if (!record) {
        return std::nullopt;
    }

    assets::PaletteRegistry colours(FIRST_COLOUR, LAST_COLOUR);
    auto read = assets::read_sprite(*record, colours);
    if (!read || read->frames().empty()) {
        return std::nullopt;
    }

    return GfxSprite{.sprite = *std::move(read), .colours = colours};
}

}  // namespace wh::game
