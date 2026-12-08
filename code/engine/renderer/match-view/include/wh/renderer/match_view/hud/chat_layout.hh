// SPDX-License-Identifier: GPL-3.0-or-later
// The chat's share of the screen, as the match's setup lays the HUD out for the
// screen's height. From 720 rows the chat is tall: its cell is 16 rows rather
// than 12, its fonts are the tall set (chat_fonts), and the players' sidebar
// takes 300 columns off the right rather than 140. The chat column is the rest,
// and the typed line is the column less 3.
#pragma once

#include <cstdint>

namespace wh::renderer::match_view {

inline constexpr std::int32_t CHAT_TALL_SCREEN = 720;
inline constexpr std::int32_t CHAT_SHORT_CELL = 12;
inline constexpr std::int32_t CHAT_TALL_CELL = 16;
inline constexpr std::int32_t CHAT_SHORT_SIDEBAR = 140;
inline constexpr std::int32_t CHAT_TALL_SIDEBAR = 300;
inline constexpr std::int32_t CHAT_LINE_INSET = 3;

// Whether a screen this many rows high has the tall chat.
[[nodiscard]] constexpr bool tall_chat(std::int32_t screen_height) { return screen_height >= CHAT_TALL_SCREEN; }

[[nodiscard]] constexpr std::int32_t chat_cell(std::int32_t screen_height) {
    return tall_chat(screen_height) ? CHAT_TALL_CELL : CHAT_SHORT_CELL;
}

[[nodiscard]] constexpr std::int32_t chat_sidebar(std::int32_t screen_height) {
    return tall_chat(screen_height) ? CHAT_TALL_SIDEBAR : CHAT_SHORT_SIDEBAR;
}

// The typed line's width in a chat column `column` wide.
[[nodiscard]] constexpr std::int32_t chat_line_width(std::int32_t column) { return column - CHAT_LINE_INSET; }

// The typed line's width in pixels on a screen of the size.
[[nodiscard]] constexpr std::int32_t chat_line_width(std::int32_t screen_width, std::int32_t screen_height) {
    return chat_line_width(screen_width - chat_sidebar(screen_height));
}

}  // namespace wh::renderer::match_view
