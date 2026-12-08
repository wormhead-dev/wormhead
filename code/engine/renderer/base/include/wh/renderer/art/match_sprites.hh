// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's registration of the match's sprites, as the display driver
// does it: a sprite read from an archive record, its colours added to a palette
// bank as it reads, kept under its number in a SpriteSet: single sprites, the
// match's sprite tables, and the surface sprites.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/load_step.hh>
#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/device_sprite.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/assets/sprites/sprite_table.hh>
#include <wh/renderer/driver/sprite_set.hh>

#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <variant>

namespace wh::renderer {

// Why a sprite the archive has did not register: its record, the sprite
// read from it, or the set.
using SpriteLoadError =
    std::variant<assets::RecordError, assets::SpriteError, assets::DeviceSpriteError, SpriteSetError>;

struct SpriteLoadFailure {
    std::uint16_t id = 0;
    SpriteLoadError error{};
};

// What a sprite's registration does with the table entry's parameter: bits
// 0..15 cap the frames, bits 16..31 are the registration flags (bit 0 rounds
// the frame choice); a parameter of 0 leaves both alone.
struct SpriteRegistration {
    std::uint16_t frame_limit = 0;
    std::uint16_t flags = 0;
};

// `name` (alternatives split by '|') from `archive`, its colours added to
// `bank`. A name the archive lacks registers nothing, and is not a failure; an
// id already registered registers nothing either (and reads nothing, adding no
// colours).
[[nodiscard]] std::expected<bool, SpriteLoadFailure> register_static_sprite(SpriteSet& sprites, std::uint16_t id,
                                                                            const assets::DirArchive& archive,
                                                                            std::string_view name,
                                                                            assets::PaletteRegistry& bank,
                                                                            SpriteRegistration registration = {});

// Each entry's file, then its fallback when the file registered nothing;
// `frame_limit`, when set, replaces the entries' (the bungee worm's). Each
// entry is a step of the loading, whether it registered or not.
[[nodiscard]] std::expected<void, SpriteLoadFailure> register_sprite_table(
    SpriteSet& sprites, std::span<const assets::SpriteTableEntry> table, const assets::DirArchive& archive,
    assets::PaletteRegistry& bank, std::uint16_t frame_limit = 0, const assets::LoadStep& step = {});

// A sprite drawn from display surfaces (layer.spr, back.spr). An id already
// registered stands.
[[nodiscard]] std::expected<bool, SpriteLoadFailure> register_surface_sprite(SpriteSet& sprites, std::uint16_t id,
                                                                             const assets::DirArchive& archive,
                                                                             std::string_view name,
                                                                             assets::PaletteRegistry& bank);

}  // namespace wh::renderer
