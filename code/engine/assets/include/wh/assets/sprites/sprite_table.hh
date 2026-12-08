// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::sprite_table -- which sprite file each of the game's sprite ids
// loads (sprite_table_data.cc), and the lookup the match does with them as it
// registers its sprites.
//
// The match registers three tables: the Gfx sprites and the bungee worm
// from the Gfx archive (bank 1) and the water sprites from the water archive
// (bank 2). An entry whose file is missing from the archive is tried again
// with its fallback file, when it has one (Gfx.dir lacks wbaz4 and wbaz5
// and their links; Gfx0.dir has them). An entry may cap the sprite's frame
// count and set its registration flags, whose bit 0 makes frame choice
// round (FrameRounding::ROUND).
//
// Sprites registered one by one rather than through a table (cdrom.spr,
// back.spr, debris.spr, layer.spr) are not listed here.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/sprites/sprite.hh>

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace wh::assets {

// The display banks the tables register into.
enum class SpriteBank : std::uint8_t {
    GFX = 1,
    WATER = 2,
    LEVEL = 3,
};

struct SpriteTableEntry {
    std::uint16_t id = 0;          // the sprite (glyph) number the game draws with, 1-0x3FF
    std::string_view file;         // the record name in the archive
    std::string_view fallback;     // tried when `file` cannot be registered; empty for none
    std::uint16_t frame_limit = 0;         // 0, or the most frames the sprite keeps (parameter bits 0-15)
    std::uint16_t registration_flags = 0;  // parameter bits 16-31; ROUND_FRAMES_FLAG among them
};

// 629 sprites from the Gfx archive, bank 1.
[[nodiscard]] std::span<const SpriteTableEntry> gfx_sprites();
// The bungee worm, bank 1. Its parameter is 0 in the table; the match sets
// it before registering (see bungee_frame_limit).
[[nodiscard]] std::span<const SpriteTableEntry> bungee_sprites();
// 62 sprites from the water archive, bank 2.
[[nodiscard]] std::span<const SpriteTableEntry> water_sprites();

// The bungee entry's frame limit: 16 when the match settings' logic version
// is 8 or more, otherwise none.
[[nodiscard]] constexpr std::uint16_t bungee_frame_limit(std::int32_t settings_version) {
    return settings_version < 8 ? 0 : 16;
}

// The registration flag that rounds a sprite's frames.
inline constexpr std::uint16_t ROUND_FRAMES_FLAG = 1;

// The rounding registration flags give a sprite.
[[nodiscard]] constexpr FrameRounding rounding_of(std::uint16_t registration_flags) {
    return (registration_flags & ROUND_FRAMES_FLAG) != 0 ? FrameRounding::ROUND : FrameRounding::TRUNCATE;
}

[[nodiscard]] constexpr FrameRounding rounding_of(const SpriteTableEntry& entry) {
    return rounding_of(entry.registration_flags);
}

// The archive record the match loads for an entry: its file, or its
// fallback when the file is missing; nothing when neither is there.
[[nodiscard]] std::optional<DirArchive::Entry> find_sprite(const DirArchive& archive, const SpriteTableEntry& entry);

}  // namespace wh::assets
