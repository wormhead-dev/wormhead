// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/art/match_fonts.hh>

#include <wh/assets/text/hud_fonts.hh>

#include <algorithm>
#include <utility>

namespace wh::renderer {

namespace {

constexpr std::uint8_t LAST_EXTENDED_FONT = 23;
constexpr std::size_t CLOCK_BACKGROUND_ENTRY = 8;

std::optional<assets::Font>& font_at(FontTable& fonts, std::uint8_t id) {
    return fonts.at(static_cast<std::size_t>(id) - 1);
}

// A font already there, or one the archive lacks, is left alone.
std::expected<void, FontLoadFailure> register_font(FontTable& fonts, std::uint8_t id, std::string_view file,
                                                   const assets::DirArchive& gfx, assets::PaletteRegistry& bank) {
    std::optional<assets::Font>& slot = font_at(fonts, id);
    if (slot) {
        return {};
    }

    const auto found = gfx.find(file);
    if (!found) {
        return {};
    }

    const auto record = gfx.record(*found);
    if (!record) {
        return std::unexpected(FontLoadFailure{.id = id, .error = record.error()});
    }

    auto font = assets::read_font(*record, bank);
    if (!font) {
        return std::unexpected(FontLoadFailure{.id = id, .error = font.error()});
    }

    slot = std::move(*font);
    return {};
}

// The colour an extension is ramped to: the sprites' bank's colour at the
// UI entry, or black where the bank has none there (the game's colour is
// unset).
assets::Rgb extension_colour(const assets::PaletteRegistry& bank, std::int32_t index) {
    if (index < bank.first_index() || index > bank.last_index()) {
        return {};
    }

    const auto entry = static_cast<std::uint8_t>(index);
    return bank.in_use(entry) ? bank.colour(entry) : assets::Rgb{};
}

// A font's .fex extension, read and merged into the font.
std::expected<void, FontLoadFailure> extend(FontTable& fonts, std::uint8_t id, assets::PaletteRegistry& bank,
                                            const UiPalette& ui, std::span<const NamedFile> extensions) {
    std::optional<assets::Font>& slot = font_at(fonts, id);
    if (!slot) {
        return {};
    }

    const std::string_view path = assets::hud_font_extension_file(id).value();
    const auto file = std::ranges::find(extensions, path, &NamedFile::path);
    if (file == extensions.end()) {
        return {};
    }

    const auto extension =
        assets::read_font_extension(file->bytes, slot->line_height(), assets::hud_font_extension_charset());
    if (!extension) {
        return std::unexpected(FontLoadFailure{.id = id, .error = extension.error()});
    }

    const std::uint8_t colour_slot = assets::hud_font_extension_colour_slot(id).value();
    const auto ramp = assets::extension_ramp(bank, extension_colour(bank, ui.at(colour_slot)));
    if (auto extended = assets::extend_font(*slot, *extension, ramp); !extended) {
        return std::unexpected(FontLoadFailure{.id = id, .error = extended.error()});
    }

    return {};
}

}  // namespace

// The HUD fonts, in the game's order.
std::expected<void, FontLoadFailure> register_hud_fonts(FontTable& fonts, const assets::DirArchive& gfx,
                                                        assets::PaletteRegistry& bank, const UiPalette& ui,
                                                        std::span<const NamedFile> extensions) {
    for (const assets::HudFontFile& file : assets::hud_font_files()) {
        if (auto registered = register_font(fonts, file.id, file.file, gfx, bank); !registered) {
            return registered;
        }
    }

    for (std::uint8_t id = 1; id <= LAST_EXTENDED_FONT; ++id) {
        if (auto extended = extend(fonts, id, bank, ui, extensions); !extended) {
            return extended;
        }
    }

    std::optional<assets::Font>& clock = font_at(fonts, assets::CLOCK_FONT_ID);
    if (!clock) {
        return {};
    }

    const auto background = static_cast<std::uint8_t>(ui.at(CLOCK_BACKGROUND_ENTRY));
    if (auto added = assets::add_clock_glyphs(*clock, background); !added) {
        return std::unexpected(FontLoadFailure{.id = assets::CLOCK_FONT_ID, .error = added.error()});
    }

    return {};
}

}  // namespace wh::renderer
