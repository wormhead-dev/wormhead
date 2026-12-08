// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/match_sprites.hh>

#include <utility>

namespace wh::renderer {

// A single sprite's registration.
std::expected<bool, SpriteLoadFailure> register_static_sprite(SpriteSet& sprites, std::uint16_t id,
                                                              const assets::DirArchive& archive, std::string_view name,
                                                              assets::PaletteRegistry& bank,
                                                              SpriteRegistration registration) {
    if (sprites.kind(id) != SpriteKind::NONE) {
        return false;
    }

    const auto found = archive.find(name);
    if (!found) {
        return false;
    }

    const auto record = archive.record(*found);
    if (!record) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = record.error()});
    }

    auto sprite = assets::read_sprite(*record, bank);
    if (!sprite) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = sprite.error()});
    }

    sprite->limit_frame_count(registration.frame_limit);
    const auto rounding = assets::rounding_of(registration.flags);
    auto decoded = StaticSprite::decode(std::move(*sprite), rounding);
    if (!decoded) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = decoded.error()});
    }

    if (auto added = sprites.add_static(id, std::move(*decoded)); !added) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = added.error()});
    }

    return true;
}

// A sprite table's registration.
std::expected<void, SpriteLoadFailure> register_sprite_table(SpriteSet& sprites,
                                                             std::span<const assets::SpriteTableEntry> table,
                                                             const assets::DirArchive& archive,
                                                             assets::PaletteRegistry& bank, std::uint16_t frame_limit,
                                                             const assets::LoadStep& step) {
    for (const assets::SpriteTableEntry& entry : table) {
        const SpriteRegistration registration{.frame_limit = frame_limit != 0 ? frame_limit : entry.frame_limit,
                                              .flags = entry.registration_flags};
        const auto registered = register_static_sprite(sprites, entry.id, archive, entry.file, bank, registration);
        if (!registered) {
            return std::unexpected(registered.error());
        }

        if (!*registered && !entry.fallback.empty()) {
            if (const auto fallback =
                    register_static_sprite(sprites, entry.id, archive, entry.fallback, bank, registration);
                !fallback) {
                return std::unexpected(fallback.error());
            }
        }

        if (step) {
            step();
        }
    }

    return {};
}

// A surface sprite's registration, read from the archive.
std::expected<bool, SpriteLoadFailure> register_surface_sprite(SpriteSet& sprites, std::uint16_t id,
                                                               const assets::DirArchive& archive, std::string_view name,
                                                               assets::PaletteRegistry& bank) {
    if (sprites.kind(id) != SpriteKind::NONE) {
        return false;
    }

    const auto found = archive.find(name);
    if (!found) {
        return false;
    }

    const auto record = archive.record(*found);
    if (!record) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = record.error()});
    }

    auto sprite = assets::read_device_sprite(*record, bank);
    if (!sprite) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = sprite.error()});
    }

    if (auto added = sprites.add_device(id, std::move(*sprite)); !added) {
        return std::unexpected(SpriteLoadFailure{.id = id, .error = added.error()});
    }

    return true;
}

}  // namespace wh::renderer
