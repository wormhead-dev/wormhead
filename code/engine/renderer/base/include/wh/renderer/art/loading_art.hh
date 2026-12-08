// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's loading screen: the CD icon WA.exe draws while a match loads,
// as the game sets it up before the loading starts, and the calls the game
// makes to show how far the loading has gone.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/renderer/art/match_sprites.hh>
#include <wh/renderer/driver/sprite_set.hh>
#include <wh/renderer/palette/palette.hh>
#include <wh/renderer/resolve/driver_call.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <memory>

namespace wh::renderer {

// Where the icon is drawn: across the middle, 48 pixels above it.
inline constexpr std::int32_t LOADING_ICON_RISE = 48;

struct LoadingArt {
    std::unique_ptr<SpriteSet> sprites{};  // cdrom.spr as sprite 1, when the archive has it
    Palette palette{};                     // the colours the loading screen is shown in
};

// The CD icon's warm-up: a bank over every free index takes cdrom.spr's colours
// from `gfx` as sprite 1 is registered, sets them into `palette`, then gives
// the indices back, which leaves the slots as they were. Index 255 is the
// display's white. An archive without cdrom.spr registers nothing.
[[nodiscard]] std::expected<void, SpriteLoadFailure> register_loading_icon(SpriteSet& sprites,
                                                                           const assets::DirArchive& gfx,
                                                                           Palette& palette);

// The loading screen's art alone, from the primary archive `gfx`.
[[nodiscard]] std::expected<LoadingArt, SpriteLoadFailure> build_loading_art(const assets::DirArchive& gfx);

// The loading screen's calls on a display `width` by `height` whose view centre
// is its middle: the whole display cleared to colour 0, then the icon's frame
// at `phase`, the loading's part done in 16.16. The percent it formats is never
// shown.
[[nodiscard]] std::array<driver::Call, 2> loading_screen_calls(std::int32_t width, std::int32_t height,
                                                               std::int32_t phase);

}  // namespace wh::renderer
