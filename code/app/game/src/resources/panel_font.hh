// SPDX-License-Identifier: GPL-3.0-or-later
// The font the weapon panel is measured with. Its rows are as tall as the
// font's lines are, so a click on the panel lands on the same weapon only on
// machines that measure it alike.
#pragma once

#include <wh/filesystem/game_folder.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::game {

// The font's number among the match's.
inline constexpr std::uint8_t PANEL_FONT = 15;

// The font's line height, from the game's files in `folder`, for a match that
// loads no picture. 0 when the files have no such font, as in a match shown
// with them (MatchResources::panel_line_height).
[[nodiscard]] std::expected<std::int32_t, std::string> panel_font_line_height(const filesystem::GameFolder& folder);

}  // namespace wh::game
