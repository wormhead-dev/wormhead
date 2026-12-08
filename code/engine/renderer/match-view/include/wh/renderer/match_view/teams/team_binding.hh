// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's reading of a team from a wh-sim match: what its
// message-3 handler draws from, and what the view keeps for it that WA.exe
// keeps in the team's object past the stream: whether its cursor is up for this
// machine's player or another's, the cursor arrow's angle easing to its way,
// the mark's phase and the utilities' strip's slide. The match's cursor events
// and the team's messages PRESENTATION, SET_CURSOR_WAY and DISPLAY_FRAME move them.
#pragma once

#include <wh/math/fixed.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/teams/team_draw.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/events/cursor.hh>
#include <wh/sim/state/match_state.hh>
#include <wh/sim/state/settings_block.hh>
#include <wh/sim/state/team.hh>

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

// This machine's cursor, which wh-controls keeps (its Cursor), and whether this
// machine's team's hold on the pointer is not on top of the pointer's focus
// stack, which draws its cursor faded.
struct CursorInput {
    math::Fixed x{};
    math::Fixed y{};
    bool faded = false;
};

// Where a team's message RENDER draws: the match's strip picture and its text object
// for the ready prompt (kind 19 in style 2).
class TeamPictures : public ReadyPicture {
public:
    [[nodiscard]] virtual renderer::IndexedSurface& strip() = 0;
    [[nodiscard]] virtual renderer::ImageId strip_image() const = 0;

protected:
    TeamPictures() = default;
    TeamPictures(const TeamPictures&) = default;
    TeamPictures(TeamPictures&&) = default;
    TeamPictures& operator=(const TeamPictures&) = default;
    TeamPictures& operator=(TeamPictures&&) = default;
};

// What the view keeps for a team between frames.
struct TeamLook {
    bool aiming = false;            // this machine's player aims with the cursor
    bool placing = false;           // another machine's player does
    std::int32_t angle = 0;         // the cursor arrow's angle
    std::int32_t angle_target = 0;
    std::int32_t mark_phase = 0;
    std::int32_t strip_slide = 0;   // 16.16: 0 hidden, 1.0 in place
};

// A weapon aimed at a point or with a direction is chosen. A weapon with a
// direction points the arrow its way at once; any other starts it at 0 turning
// to 0x9FFB. The cursor is up for this machine's player when the team is its
// (the settings' local_player), else for another's.
void cursor_taken(TeamLook& look, const sim::Team& team, const sim::MatchState& match);

// A team's message PRESENTATION.
void cursor_released(TeamLook& look);

// Message AIM_POSITION: the cursor put at its x (16.16) turns the arrow of a weapon
// without a direction away from the map's right edge: 0x6800 past 4 pixels from
// it, 0x9FFB short of that. Message SET_TARGET's placing (the Teleport's) never turns
// it.
void cursor_placed(TeamLook& look, const sim::Team& team, const sim::MatchState& match,
                   const sim::CursorPlaced& placed);

// Message POINTER_MOVED: the cursor moved between steps to `x` (16.16) turns the arrow as
// message AIM_POSITION's does.
void cursor_moved(TeamLook& look, const sim::Team& team, const sim::MatchState& match, std::int32_t x);

// Message SET_CURSOR_WAY: the arrow turns to `way` (1 or -1) times 0x2000, even when that
// is the way it had.
void cursor_turned(TeamLook& look, std::int32_t way);

// Message PRESENTATION: the mark's phase moves on 0xCCC, and the arrow turns a fifth of
// the way to its target (0x3333 / 65536), at least 0x400, and snaps within
// 0x400.
void ease_team(TeamLook& look);

// Message DISPLAY_FRAME: the strip slides `speed` toward in place while the team has its
// turn, the weapon panel is not opening (wh-controls'
// WeaponPanel::slide_target()), the team has a utility (its flags' low byte),
// this machine sees it and no instant replay plays; toward hidden otherwise.
void slide_team_strip(TeamLook& look, const sim::Team& team, const sim::MatchState& match,
                      std::span<const bool> team_seen, std::int32_t panel_slide_target, std::int32_t speed);

// What the strip's drawing reads.
[[nodiscard]] TeamStripScene team_strip_scene(const sim::MatchState& match, const sim::Team& team, const TeamLook& view,
                                              const HudLook& look, renderer::ImageId image);

// What the cursor's drawing reads: the targets' pictures by the cursor's
// handle, the camera's centre.
[[nodiscard]] TeamCursorScene team_cursor_scene(const sim::MatchState& match, const sim::Team& team,
                                                const TeamLook& view, std::span<const bool> team_seen,
                                                const CursorInput& cursor, math::Fixed view_x,
                                                std::span<const TargetPicture> targets);

// The team's name in the match's settings (in its roster record).
[[nodiscard]] std::string team_name(const sim::SettingsBlock& settings, std::int32_t team);

// What the ready prompt reads; `name` and `ready_label` (string 1735) outlive
// it.
[[nodiscard]] ReadyPromptScene ready_prompt_scene(const sim::Team& team, const HudLook& look, std::string_view name,
                                                  std::string_view ready_label);

}  // namespace wh::renderer::match_view
