// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/sprites/glyph_timings.hh>

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/sprites/sprite_table.hh>

#include <span>
#include <string_view>
#include <utility>

namespace wh::assets {

namespace {

// Registers one table's sprites: the file, or its fallback when the archive
// lacks the file, with the entry's frame limit.
std::expected<void, GlyphTimingFailure> register_table(std::span<const SpriteTableEntry> table,
                                                       const DirArchive& archive, std::uint16_t frame_limit,
                                                       GlyphTimings& timings) {
    // The colours a sprite adds do not change its timing; each read gets its
    // own registry.
    for (const SpriteTableEntry& entry : table) {
        const auto found = find_sprite(archive, entry);
        if (!found) {
            continue;
        }

        const auto record = archive.record(*found);
        if (!record) {
            return std::unexpected(GlyphTimingFailure{entry.id, SpriteError::TRUNCATED});
        }

        PaletteRegistry registry(1, 255);
        auto sprite = read_sprite(*record, registry);
        if (!sprite) {
            return std::unexpected(GlyphTimingFailure{entry.id, sprite.error()});
        }

        sprite->limit_frame_count(frame_limit != 0 ? frame_limit : entry.frame_limit);
        timings[entry.id] = static_timing(*sprite);
    }

    return {};
}

// One sprite registered by name, with no frame limit. A missing record is
// left out, as WA.exe leaves a sprite it cannot find.
std::expected<void, GlyphTimingFailure> register_one(std::uint16_t id, std::string_view name, const DirArchive& archive,
                                                     GlyphTimings& timings) {
    const auto found = archive.find(name);
    if (!found) {
        return {};
    }

    const auto record = archive.record(*found);
    if (!record) {
        return std::unexpected(GlyphTimingFailure{id, SpriteError::TRUNCATED});
    }

    PaletteRegistry registry(1, 255);
    const auto sprite = read_sprite(*record, registry);
    if (!sprite) {
        return std::unexpected(GlyphTimingFailure{id, sprite.error()});
    }

    timings[id] = static_timing(*sprite);
    return {};
}

}  // namespace

AnimationTiming static_timing(const Sprite& sprite) {
    std::int32_t divisor = sprite.frame_count();

    if ((sprite.playback() & std::to_underlying(SpritePlayback::PING_PONG)) != 0) {
        divisor = 2 * divisor - 1;
    }

    return AnimationTiming{
        .speed = static_cast<std::int32_t>(sprite.animation_rate()),
        .wraps = sprite.playback() & std::to_underlying(SpritePlayback::LOOP),
        .divisor = divisor,
    };
}

std::expected<GlyphTimings, GlyphTimingFailure> match_glyph_timings(const MatchSpriteArchives& archives,
                                                                    std::int32_t settings_version) {
    GlyphTimings timings{};
    if (auto done = register_one(CDROM_SPRITE, "cdrom.spr", archives.gfx, timings); !done) {
        return std::unexpected(done.error());
    }

    if (auto done = register_table(gfx_sprites(), archives.gfx, 0, timings); !done) {
        return std::unexpected(done.error());
    }

    if (auto done = register_table(bungee_sprites(), archives.gfx, bungee_frame_limit(settings_version), timings);
        !done) {
        return std::unexpected(done.error());
    }

    if (auto done = register_table(water_sprites(), archives.water, 0, timings); !done) {
        return std::unexpected(done.error());
    }

    if (archives.level != nullptr) {
        if (auto done = register_one(DEBRIS_SPRITE, "debris.spr", *archives.level, timings); !done) {
            return std::unexpected(done.error());
        }
    }

    return timings;
}

}  // namespace wh::assets
