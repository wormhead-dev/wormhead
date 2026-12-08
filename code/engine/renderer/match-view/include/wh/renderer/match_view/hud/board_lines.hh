// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's message board lines: what each of the board's 20
// lines shows. The match keeps the board's ring and timing (wh::sim::LineQueue)
// and tells each line as it joins (wh::sim::LineQueued); the line's text, its
// font and the team it waits on are kept here, and read back for the board's
// drawing.
#pragma once

#include <wh/renderer/match_view/hud/board.hh>
#include <wh/renderer/match_view/hud/hud_binding.hh>
#include <wh/renderer/match_view/hud/hud_slides.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/state/match_state.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace wh::renderer::match_view {

inline constexpr std::size_t BOARD_LINE_COUNT = 20;
// WA.exe keeps 127 characters of a line and its terminator.
inline constexpr std::size_t BOARD_TEXT_SIZE = 127;
// The teams the board knows by number, 0 for none.
inline constexpr std::size_t BOARD_TEAM_SLOTS = 7;

struct BoardLine {
    std::int32_t team = 0;    // the line's team, the message's word 0
    bool long_hold = false;   // the message's kind is negative
    bool team_only = false;   // the message's word 1: shown only where its team is
    std::int32_t slot = 0;    // its font slot, from the kind
    std::string text;
};

using BoardLines = std::array<BoardLine, BOARD_LINE_COUNT>;

enum class BoardLineError : std::uint8_t {
    SLOT_OUTSIDE,  // the line's slot past the board's 20
    KIND_OUTSIDE,  // the kind past the font table's 29 (WA.exe reads the table after it)
};

// The font slot of a line of `kind` (the game's table, by the kind's
// magnitude), or nothing past the table.
[[nodiscard]] std::expected<std::int32_t, BoardLineError> board_line_slot(std::int32_t kind);

// The line's store half of message STATUS_LINE: at the slot the match gave it, its
// kind's font, its team and `text`, cut to 127 characters.
[[nodiscard]] std::expected<void, BoardLineError> join_board_line(BoardLines& lines, const sim::LineQueued& joined,
                                                                  std::string_view text);

// What the board's drawing reads: the board's state from the match, the shown
// line from `lines`, and whether its team is seen on this machine (`team_seen`,
// by team number).
[[nodiscard]] BoardScene board_scene(const sim::MatchState& match, const BoardLines& lines, const HudLook& look,
                                     const HudSlides& slides, const std::array<bool, BOARD_TEAM_SLOTS>& team_seen);

}  // namespace wh::renderer::match_view
