// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's drawing of a team, from its object's message RENDER:
// the strip of its active utilities sliding in at the screen's centre, the mark
// over its worm and the target cursor, and the ready prompt counting down to
// its turn.
#pragma once

#include <wh/ids/weapon.hh>
#include <wh/math/fixed.hh>
#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/image_id.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/image_view.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

// The utilities' icons the strip shows (the first of each pair), one a bit of
// the team's flags.
inline constexpr std::size_t STRIP_ICON_COUNT = 8;
using StripIcons = std::array<std::optional<renderer::ImageView>, STRIP_ICON_COUNT>;

// The match's one strip picture: 226 by 30 pixels, redrawn when the shown mask
// changes.
inline constexpr std::int32_t STRIP_WIDTH = 226;
inline constexpr std::int32_t STRIP_HEIGHT = 30;

struct StripSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const StripSize&, const StripSize&) = default;
};

// What the strip keeps between frames: the mask it shows and its size.
struct StripState {
    std::uint32_t shown_mask = 0;
    StripSize size{};
};

// Its border and inside, fixed when made.
struct StripColours {
    std::int32_t border = 0;
    std::int32_t inside = 0;
};

// Nothing for no mask; else a box one icon cell (28 pixels) a set bit with an
// icon, the icons copied in from (2, 2).
[[nodiscard]] std::expected<std::optional<StripSize>, renderer::BlitFault> compose_strip(
    renderer::IndexedSurface& picture, StripState& state, std::uint32_t mask, const StripIcons& icons,
    StripColours colours);

struct TeamStripScene {
    std::int32_t slide = 0;          // 16.16: 0 hidden, 1.0 in place
    std::uint32_t flags = 0;         // the team's flags
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    renderer::ImageId image{};         // the strip picture's
};

// The strip, 10 pixels left of and 23 above the screen's centre, sliding in
// from the right.
[[nodiscard]] std::expected<void, renderer::BlitFault> draw_team_strip(const TeamStripScene& team,
                                                                       renderer::IndexedSurface& picture,
                                                                       StripState& state, const StripIcons& icons,
                                                                       StripColours colours, renderer::DrawList& list);

// A preview a placing weapon draws at the cursor: its picture and size.
struct TargetPicture {
    renderer::ImageId image{};
    std::int32_t width = 0;
    std::int32_t height = 0;
};

struct TeamCursorScene {
    // An invisible team (its flags' bit 3) not shown to the others draws
    // nothing.
    bool hidden = false;
    // The mark over its worm: where, its phase and the team's colour.
    bool marked = false;
    math::Fixed mark_x{};
    math::Fixed mark_y{};
    std::int32_t mark_phase = 0;
    std::int32_t colour = 0;
    bool aiming = false;
    bool placing = false;
    // The cursor's sound, none (negative) or still playing; with `aiming` it
    // draws the cursor faded (0x8000000).
    bool sound_held = false;
    math::Fixed cursor_x{};
    math::Fixed cursor_y{};
    math::Fixed view_x{};
    ids::Weapon weapon = ids::Weapon::NONE;
    bool worm_awaiting_spawn = false;  // Teleport's worm still to place
    std::int32_t logic_version = 0;
    std::int32_t preview = 0;     // a girder's or bridge's, 0 for none
    TargetPicture picture{};
    std::int32_t angle = 0;
};

// The cursor's drawing. Returns what the drawing adds to the frame's lean
// (which the frame clears as it starts): 200 while the cursor is left of the
// view's centre, -200 otherwise, 0 when no cursor is drawn.
[[nodiscard]] std::int32_t draw_team_cursor(const TeamCursorScene& team, renderer::DrawList& list);

struct ReadyPromptScene {
    std::int32_t countdown_ms = 0;
    std::int32_t frame_count = 0;    // blinks in the team's colour every 25
    std::int32_t colour = 0;
    std::string_view team_name{};    // the team's name in the match's settings
    std::string_view ready_label{};  // string 1735
    std::int32_t background = 0;
    std::int32_t border = 0;
    std::int32_t screen_height = 0;
};

// The prompt's text: the game's template filled with the team's name, the
// seconds left, rounded up, and the label.
[[nodiscard]] std::string ready_text(const ReadyPromptScene& team);

// Where the prompt is drawn (the match's text object).
class ReadyPicture {
public:
    virtual ~ReadyPicture() = default;
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(const TextRequest& request) = 0;

protected:
    ReadyPicture() = default;
    ReadyPicture(const ReadyPicture&) = default;
    ReadyPicture(ReadyPicture&&) = default;
    ReadyPicture& operator=(const ReadyPicture&) = default;
    ReadyPicture& operator=(ReadyPicture&&) = default;
};

// While it counts down, 64 pixels below the screen's top.
[[nodiscard]] std::expected<void, TextImageError> draw_ready_prompt(const ReadyPromptScene& team, ReadyPicture& picture,
                                                                    renderer::DrawList& list);

}  // namespace wh::renderer::match_view
