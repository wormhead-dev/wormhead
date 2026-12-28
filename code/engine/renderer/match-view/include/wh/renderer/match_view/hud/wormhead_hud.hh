// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's own match HUD line, in a match of its own modes: what the round
// waits for, in the game's font and box under the board. The frontend hands it
// the words.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/text/text_image.hh>

#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

// What WORMHEAD's HUD draws: the phase line, empty for none, on the look's
// view.
struct WormheadHudScene {
    std::string phase;
    std::int32_t screen_height = 0;
    std::int32_t background = 0;
    std::int32_t border = 0;
};

// What the HUD's drawing reads, for a line that says `phase`.
[[nodiscard]] WormheadHudScene wormhead_hud_scene(const HudLook& look, std::string_view phase);

// Draws the phase line, centred at the top of the view under the board's line,
// or lower, under whatever `list` already puts there on the screen: a board of
// two lines, a team's ready prompt, or on a narrow view the replay clock.
[[nodiscard]] std::expected<void, TextImageError> draw_wormhead_hud(const WormheadHudScene& scene,
                                                                    BoardPictures& pictures, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
