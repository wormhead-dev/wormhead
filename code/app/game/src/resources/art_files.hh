// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/match_art.hh>
#include <wh/renderer/art/match_fonts.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::game {

// The files a match's art is built from, opened from the game's folder as WA
// opens them for a match it shows: Gfx0.dir, Water.dir, the theme's Level.dir
// that land.dat names, and the HUD fonts' extensions. They stay open for the art's builder
// (renderer::build_match_art), which only reads them.
class ArtFiles {
public:
    // The files for a match on the land `land_dat`, as its setup built it.
    // A theme whose Level.dir doesn't open is left out: the art's builder
    // refuses then, if the land needs it.
    [[nodiscard]] static std::expected<ArtFiles, std::string> open(const filesystem::GameFolder& folder,
                                                                   std::vector<std::uint8_t>&& land_dat);

    // What the art's builder reads, with the teams' own pictures.
    [[nodiscard]] renderer::MatchArtFiles files(std::span<const renderer::TeamPictures> teams = {}) const;

private:
    struct Extension {
        std::string_view path;
        std::vector<std::uint8_t> bytes;
    };

    ArtFiles(assets::DirArchive&& gfx, assets::DirArchive&& water, std::optional<assets::DirArchive>&& level,
             std::vector<std::uint8_t>&& land_dat, std::vector<Extension>&& extensions);

    assets::DirArchive gfx_;
    assets::DirArchive water_;
    std::optional<assets::DirArchive> level_;
    std::vector<std::uint8_t> land_dat_;
    std::vector<Extension> extensions_;
    // The extensions as the builder takes them: views of extensions_' bytes,
    // which a move leaves where they are.
    std::vector<renderer::NamedFile> named_;
};

}  // namespace wh::game
