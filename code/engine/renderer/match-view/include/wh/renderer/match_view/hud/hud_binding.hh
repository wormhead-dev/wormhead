// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of the manager's HUD from a wh-sim match:
// what the turn clock (TurnTimerScene), the team panel (TeamPanelScene) and the
// replay clock (ReplayClockScene) take from the match's state and its settings
// block, and what they take from the display and the frontend instead (HudLook,
// HudSlides), which the match does not hold.
#pragma once

#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/hud_slides.hh>
#include <wh/renderer/match_view/hud/team_panel.hh>
#include <wh/renderer/match_view/hud/turn_timer.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

namespace wh::renderer::match_view {

// The HUD's palette entries, filled when the match's pictures load. Entry 1 + c
// is team colour c's.
inline constexpr std::size_t HUD_PALETTE_SIZE = 11;
enum class HudColour : std::uint8_t {
    FIRST_TEAM = 1,
    SECOND_TEAM = 2,
    TEXT_BORDER = 7,
    BACKGROUND = 8,
    HIGHLIGHT = 9,
};

// What the HUD reads that is the display's or the frontend's.
struct HudLook {
    std::array<std::int32_t, HUD_PALETTE_SIZE> palette{};
    // The frame's view: the map's width and height at most, the height less the
    // weapon panel; and the height the frame before had (this frame's on the
    // first).
    std::int32_t view_width = 0;
    std::int32_t view_height = 0;
    std::int32_t last_view_height = 0;
    std::int32_t between_steps = 0;     // 16.16 of a step
    std::int32_t frames_shown = 0;      // the frames drawn, which blink the active team
    // The frames shown, 16.16 (each frame's slice summed); the replay's "R"
    // turns with it.
    std::int32_t time_shown = 0;
    std::int32_t replay_end = 0;        // the frame the instant replay was armed at
    // The display's size, which the crates' pointers measure from.
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    // The frontend's larger text option, which spaces the worms' tag rows
    // wider.
    bool large_text = false;
    // The frontend's options, past the settings block's end: the clocks to the
    // step, the clock's limit and the step's divisor.
    bool precise = false;
    std::int32_t clock_limit = 0;
    std::int32_t step_divisor = 0;
};

[[nodiscard]] std::int32_t hud_colour(const HudLook& look, HudColour colour);

// The match's manager (the tree's root), or nothing before it is built.
[[nodiscard]] const sim::Manager* find_manager(const sim::MatchState& match);

// Set by its constructor: the digits the precise clock shows after the seconds:
// 2 when the step's divisor divides 100, 3 when it divides 1000, else 4.
[[nodiscard]] std::int32_t timer_resolution(std::int32_t step_divisor);

// The team colour of team `team` (1-based): its roster record's colour byte
[[nodiscard]] std::int32_t team_colour(const sim::SettingsBlock& settings, std::int32_t team);

// What the turn clock's drawing reads.
[[nodiscard]] TurnTimerScene turn_timer_scene(const sim::MatchState& match, const sim::Manager& manager,
                                              const sim::SettingsBlock& settings, const HudLook& look);

// What the team panel's drawing reads. `flags` are the teams' flag pictures and
// `line_height` the names' line height less one, both the pictures'.
[[nodiscard]] TeamPanelScene team_panel_scene(const sim::MatchState& match, const sim::Manager& manager,
                                              const sim::SettingsBlock& settings, const HudLook& look,
                                              const HudSlides& slides,
                                              const std::array<std::optional<renderer::ImageId>, 6>& flags,
                                              std::int32_t line_height);

// What the weapon panel's slide reads.
[[nodiscard]] ReplayClockScene replay_clock_scene(const sim::MatchState& match, const HudLook& look,
                                                  const HudSlides& slides);

}  // namespace wh::renderer::match_view
