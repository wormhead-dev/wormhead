// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's team panel, from the manager's message RENDER: the
// alliances' groups top to bottom, each with its teams' health bars, pairs that
// swap places sliding past each other and a beaten team falling off; every
// team's name, bar and flag are screen pictures (type 1) placed from the
// screen's centre. The lists and their animations are the match's
// (wh::sim::Standings); everything else here is what they look like.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/record.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/sim/state/match_transient.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>

namespace wh::renderer::match_view {

// One team's look on the panel (team k at index k - 1).
struct TeamBarLook {
    std::string name;            // the roster record's name
    bool name_hidden = false;    // the scheme's team byte 2: neither name nor flag shown
    std::int32_t colour_slot = 0;  // the team's colour: the name's font slot
    std::int32_t fill = 0;       // the palette table's entry for that colour
    bool active = false;         // the team has a worm on its turn
    std::int32_t health = 0;     // 16.16, the bar's displayed fill
    std::int32_t flame = 0;      // the roster record's flame word: a burning bar (1 or 2+)
    std::optional<renderer::ImageId> flag;  // the team's flag picture, 20 by 17
};

struct TeamPanelScene {
    std::array<TeamBarLook, 6> teams{};
    std::int32_t line_height = 0;   // a bar's height less one
    std::int32_t frame = 0;         // the active team blinks every 25
    bool names_shown = true;        // the settings' name_hiding (signed) below 2
    std::int32_t outer = 0;
    std::int32_t border = 0;
    std::int32_t highlight = 0;     // the blinking team's fill
    std::int32_t screen_height = 0;
    std::int32_t slide = 0;         // kept between the two below
    std::int32_t slide_low = 0;
    std::int32_t slide_high = 0;
};

// Where a team's name, bar and flames are drawn: wh::renderer::match_view's own
// pictures or a game's text objects and buffers.
class TeamPanelPictures {
public:
    virtual ~TeamPanelPictures() = default;
    // The team's name text.
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> name(std::int32_t team,
                                                                         const TextRequest& request) = 0;
    // The team's bar, 128 wide by line_height + 1.
    [[nodiscard]] virtual renderer::IndexedSurface& bar(std::int32_t team) = 0;
    [[nodiscard]] virtual renderer::ImageId bar_image(std::int32_t team) const = 0;
    // The burning bar's flames, recoloured (from the HUD graphics); nothing
    // when the match has none.
    [[nodiscard]] virtual std::optional<renderer::ImageView> flames(std::int32_t which) = 0;

protected:
    TeamPanelPictures() = default;
    TeamPanelPictures(const TeamPanelPictures&) = default;
    TeamPanelPictures(TeamPanelPictures&&) = default;
    TeamPanelPictures& operator=(const TeamPanelPictures&) = default;
    TeamPanelPictures& operator=(TeamPanelPictures&&) = default;
};

// What a team's bar keeps between frames: the width and the blink it was last
// drawn at.
struct TeamBarState {
    std::int32_t width = 0;
    std::int32_t highlight = 0;
};

enum class TeamPanelError : std::uint8_t {
    NAME_FONT_OUT_OF_TABLE,  // the name's style and slot outside the 40 fonts
    NAME_NO_FONT,            // the driver has no font for the name
    FLAMES_OUTSIDE,          // the flames' rows end before the bar's (WA.exe reads past them)
};

// The team panel's drawing.
[[nodiscard]] std::expected<void, TeamPanelError> draw_team_panel(const sim::Standings& panel,
                                                                  const TeamPanelScene& scene,
                                                                  std::array<TeamBarState, 6>& bars,
                                                                  TeamPanelPictures& pictures,
                                                                  renderer::DrawList& list);

// The bar's frame `width` by `height`: `outer` all round, a border inset by one
// with its inner corners filled in, `fill` inside with its corners touched with
// `outer`, and the four true corners cleared to 0.
void draw_bar_frame(renderer::IndexedSurface& bar, std::int32_t border, std::int32_t fill, std::int32_t outer,
                    std::int32_t width, std::int32_t height);

}  // namespace wh::renderer::match_view
