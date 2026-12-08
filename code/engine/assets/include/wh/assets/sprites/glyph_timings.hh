// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::glyph_timings -- how each sprite id animates in a match, as
// the match registers its sprites and the display reads their timings back:
// the Gfx table and the bungee worm from the primary Gfx archive, the water
// table from the water archive, and the sprites the match registers one by
// one.
//
// A static sprite's timing is its header's: the animation rate, whether it
// loops, and its frame count, 2n - 1 when it plays back and forth.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/sprites/sprite.hh>
#include <wh/ids/sprite_ids.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <utility>

namespace wh::assets {

struct AnimationTiming {
    std::int32_t speed = 0;    // what the phase moves by, times the frame delta
    std::int32_t wraps = 0;    // 1: the phase wraps; 0: it stops at the end
    std::int32_t divisor = 0;  // the frames the phase runs through

    friend bool operator==(const AnimationTiming&, const AnimationTiming&) = default;
};

// Sprite ids are 1..0x3FF; an id nothing registered has no timing.
inline constexpr std::size_t SPRITE_ID_COUNT = 0x400;

using GlyphTimings = std::array<std::optional<AnimationTiming>, SPRITE_ID_COUNT>;

// A static sprite's timing, on a sprite as a registration left it (frame
// limit applied).
[[nodiscard]] AnimationTiming static_timing(const Sprite& sprite);

struct MatchSpriteArchives {
    const DirArchive& gfx;    // the primary archive the match opened
    const DirArchive& water;  // data\Gfx\Water.dir
    // The theme's Level.dir when the landscape takes its art from it;
    // nothing otherwise.
    const DirArchive* level = nullptr;
};

// The sprites the match registers one by one, as static sprites with no
// frame limit: cdrom.spr from the Gfx archive while it reserves the CD
// icon's colours, and debris.spr from the level archive.
inline constexpr std::uint16_t CDROM_SPRITE = std::to_underlying(ids::Sprite::CDROM);
inline constexpr std::uint16_t DEBRIS_SPRITE = std::to_underlying(ids::Sprite::DEBRIS);

struct GlyphTimingFailure {
    std::uint16_t id = 0;
    SpriteError error{};
};

// Every static sprite the match registers, with its timing. (The animated
// layer.spr and back.spr, 620 and 621, are drawing only and left out.) A table entry
// whose file the archive lacks is left out, as WA.exe leaves it; a record
// that does not read stops with its id. `settings_version` is the match
// settings' logic version, which caps the bungee worm's frames from 8.
[[nodiscard]] std::expected<GlyphTimings, GlyphTimingFailure> match_glyph_timings(const MatchSpriteArchives& archives,
                                                                                  std::int32_t settings_version);

}  // namespace wh::assets
