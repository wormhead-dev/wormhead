// SPDX-License-Identifier: GPL-3.0-or-later
#include <resources/panel_font.hh>

#include <wh/assets/pictures/palette_registry.hh>
#include <wh/assets/text/font.hh>
#include <wh/assets/text/hud_fonts.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_data_loader.hh>

#include <algorithm>
#include <cstdint>
#include <expected>
#include <format>
#include <limits>
#include <string>
#include <string_view>

namespace wh::game {

std::expected<std::int32_t, std::string> panel_font_line_height(const filesystem::GameFolder& folder) {
    // The archive a match is shown from (ArtFiles).
    const std::string_view gfx_path = match_setup::gfx_archive_path(match_setup::GfxArchive::GFX0);
    const auto gfx = match_setup::open_archive(folder, gfx_path);
    if (!gfx) {
        return std::unexpected(std::format("{} doesn't open", gfx_path));
    }

    const auto fonts = assets::hud_font_files();
    const auto file = std::ranges::find(fonts, PANEL_FONT, &assets::HudFontFile::id);
    if (file == fonts.end()) {
        return 0;
    }

    const auto found = gfx->find(file->file);
    if (!found) {
        return 0;
    }

    // Only for the font's size: its colours go nowhere.
    assets::PaletteRegistry colours(0, std::numeric_limits<std::uint8_t>::max());
    const auto record = gfx->record(*found);
    if (!record) {
        return std::unexpected("the weapon panel's font isn't whole");
    }

    const auto font = assets::read_font(*record, colours);
    if (!font) {
        return std::unexpected("the weapon panel's font doesn't read");
    }

    return font->line_height();
}

}  // namespace wh::game
