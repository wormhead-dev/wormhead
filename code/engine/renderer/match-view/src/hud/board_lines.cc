// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/board_lines.hh>

#include <wh/renderer/match_view/text/text_image.hh>

namespace wh::renderer::match_view {

// The font slot of each kind's magnitude: a team's lines (its speech bank + 17)
// take its colour's slot; a weapon's status (23) takes 6.
std::expected<std::int32_t, BoardLineError> board_line_slot(std::int32_t kind) {
    const std::uint32_t magnitude = kind < 0 ? 0U - static_cast<std::uint32_t>(kind) : static_cast<std::uint32_t>(kind);
    if (magnitude >= FONT_SLOTS.size()) {
        return std::unexpected(BoardLineError::KIND_OUTSIDE);
    }

    return FONT_SLOTS[magnitude];
}

// A worm's death on the board, past the ring the match keeps.
std::expected<void, BoardLineError> join_board_line(BoardLines& lines, const sim::LineQueued& joined,
                                                    std::string_view text) {
    if (joined.slot >= lines.size()) {
        return std::unexpected(BoardLineError::SLOT_OUTSIDE);
    }

    const auto slot = board_line_slot(joined.line.kind);
    if (!slot) {
        return std::unexpected(slot.error());
    }

    lines[joined.slot] = {.team = joined.line.team,
                          .long_hold = joined.line.kind < 0,
                          .team_only = joined.line.team_only != 0,
                          .slot = *slot,
                          .text = std::string(text.substr(0, BOARD_TEXT_SIZE))};
    return {};
}

// What the board's drawing reads.
BoardScene board_scene(const sim::MatchState& match, const BoardLines& lines, const HudLook& look,
                       const HudSlides& slides, const std::array<bool, BOARD_TEAM_SLOTS>& team_seen) {
    const sim::LineQueue& board = match.transient.lines;
    BoardScene scene;
    scene.showing = board.state != sim::LineState::NONE;
    scene.fade = board.fade;
    scene.background = hud_colour(look, HudColour::BACKGROUND);
    scene.border = hud_colour(look, HudColour::TEXT_BORDER);
    scene.screen_height = look.view_height;
    scene.replay_slide = slides.replay;

    if (scene.showing) {
        const BoardLine& line = lines[board.tail % lines.size()];
        scene.text = line.text;
        scene.slot = line.slot;
        scene.team_only = line.team_only;
        const auto team = static_cast<std::uint32_t>(line.team);
        scene.team_shown = team < team_seen.size() && team_seen[team];
    }

    return scene;
}

}  // namespace wh::renderer::match_view
