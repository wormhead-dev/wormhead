// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::build_match_art -- everything a match draws with, in WA.exe's
// palette indices, loaded in the order the game loads it for a match:
// - the CD icon's warm-up (loading_art.hh);
// - the three banks and the UI palette;
// - the HUD fonts;
// - the landscape's art;
// - the aim arrows;
// - the sprite tables;
// - the water and theme surface sprites and debris.spr;
// - the sky gradient;
// - the water's fill colour;
// - the weapon panel's pictures and the teams' flags and gravestones;
// - unless headless, the blend tables;
// - the banks' colours set into the palette.
// A match that needs the secondary (GfxC) archive, for logic versions before 33 from a numbered archive or before -2
// otherwise, is refused.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/load_step.hh>
#include <wh/renderer/art/hud_art.hh>
#include <wh/renderer/art/land_art.hh>
#include <wh/renderer/art/match_fonts.hh>
#include <wh/renderer/art/match_sprites.hh>
#include <wh/renderer/art/palette_slots.hh>
#include <wh/renderer/art/sky_gradient.hh>
#include <wh/renderer/art/ui_palette.hh>
#include <wh/renderer/driver/sprite_set.hh>
#include <wh/renderer/palette/palette.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <optional>
#include <span>
#include <variant>

namespace wh::renderer {

// The archives and files the match reads, opened by the frontend.
struct MatchArtFiles {
    const assets::DirArchive& gfx;  // the primary archive: Gfx0.dir, Gfx1.dir or Gfx.dir
    // Gfx0.dir or Gfx1.dir: colours.img gives the UI palette, and the sprites'
    // bank is wider.
    bool numbered = false;
    const assets::DirArchive& water;         // data\Gfx\Water.dir
    const assets::DirArchive* level = nullptr;  // the theme's Level.dir land.dat names, when it opens
    std::span<const std::uint8_t> land_dat{};
    std::span<const NamedFile> files{};  // Data\Gfx\FontExt\*.fex
    std::span<const TeamPictures> teams{};  // the match's teams' own pictures, in order
};

struct MatchArtOptions {
    std::int32_t logic_version = 0;  // the replay settings' logic version
    ColourSet colour_set = ColourSet::STANDARD;  // the frontend's colour option
    bool headless = false;           // no CD icon, no fonts
    bool local_build_560_to_1130 = false;  // wh::sim's VersionCompatFlags
    RedWeight red_weight = RedWeight::NORMAL;  // the display's red weight
};

// The aim arrows, one per 1/32 of a turn (arrow00.img to arrow31.img).
inline constexpr std::size_t AIM_ARROW_COUNT = 32;
inline constexpr std::size_t MAX_TEAMS = 6;

struct MatchArt {
    PaletteSlots slots{};
    SpriteBanks banks;
    UiPalette ui{};
    FontTable fonts{};
    std::unique_ptr<SpriteSet> sprites{};
    LandArt land{};
    // The aim arrow pictures, in the sprites' bank; a missing one is left out
    // (WA.exe faults on it).
    std::array<std::optional<assets::Image>, AIM_ARROW_COUNT> aim_arrows{};
    SkyGradient sky{};
    PanelArt panel{};
    // Team k at k - 1.
    std::array<std::optional<assets::Image>, MAX_TEAMS> flags{};
    std::array<std::optional<TeamGrave>, MAX_TEAMS> graves{};
    // fill.img's pixel (0, 0) in the water's bank.
    std::int32_t water_colour = 0;
    // The display driver's blend tables; none when headless.
    std::unique_ptr<BlendTables> blend{};
    // The 256 colours the frame is shown with once the banks are flushed.
    Palette palette{};
};

enum class MatchArtProblem : std::uint8_t {
    SECONDARY_ARCHIVE_NEEDED,  // an old logic version's GfxC archive (not read yet)
    FILL_MISSING,              // Water.dir has no fill.img, or it does not read
    TOO_MANY_TEAMS,            // more than max_teams
};

using MatchArtError = std::variant<MatchArtProblem, SpriteLoadFailure, FontLoadFailure, LandArtError>;

// The art half of a match's loading. `step` is called for each step of the
// loading WA.exe counts in it: two of its own, then each sprite table entry.
[[nodiscard]] std::expected<MatchArt, MatchArtError> build_match_art(const MatchArtFiles& files,
                                                                     const MatchArtOptions& options,
                                                                     const assets::LoadStep& step = {});

}  // namespace wh::renderer
