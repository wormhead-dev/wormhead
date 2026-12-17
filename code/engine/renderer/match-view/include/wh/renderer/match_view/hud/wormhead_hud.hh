// SPDX-License-Identifier: GPL-3.0-or-later
// WORMHEAD's own match HUD line: the turn's phase and clock under the realtime
// rule, the race's winner, whether the machine waits for the others, and the
// zone's warning line. It reads the match only.
#pragma once

#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::renderer::match_view {

// What WORMHEAD's HUD draws: the phase line and the zone's warning line, each
// empty for none, on the look's view.
struct WormheadHudScene {
    std::string phase;
    std::string zone;
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    std::int32_t background = 0;
    std::int32_t border = 0;
};

// The phase line: the race's winner or "Race", the hidden move's or aim's
// clock, the look's clock, "Fire", or "Waiting for others"; empty for a match
// outside WORMHEAD's realtime rule or between turns.
[[nodiscard]] std::string wormhead_phase_text(const sim::MatchState& match, bool waiting_for_others);

// The zone's warning line: the turns to its next closure or to the water, or
// "Zone final"; empty without the zone rule.
[[nodiscard]] std::string wormhead_zone_text(const sim::MatchState& match);

// What the HUD's drawing reads.
[[nodiscard]] WormheadHudScene wormhead_hud_scene(const sim::MatchState& match, const HudLook& look,
                                                  bool waiting_for_others);

// Draws the phase and zone lines, centred at the top of the view under the
// board.
[[nodiscard]] std::expected<void, TextImageError> draw_wormhead_hud(const WormheadHudScene& scene,
                                                                    BoardPictures& pictures, renderer::DrawList& list);

}  // namespace wh::renderer::match_view
