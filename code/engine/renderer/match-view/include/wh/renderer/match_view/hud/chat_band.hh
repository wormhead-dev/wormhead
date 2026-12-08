// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's chat band in motion, the engine's own state around
// the chat panel: the band's slide down while the line is open, the history's
// shown top easing back to its rest, the history due to be copied into the
// band, the line's cursor blink and the players' sidebar due a redraw.
// draw_chat_panel reads them; the front end's clock and the chat line's keys
// move them.
//
// Not here: the engine's copy at the two marked frames, and a chat key that
// changes nothing (the history opened again, a line count at its end), which
// WA.exe also marks the history to copy.
#pragma once

#include <wh/renderer/match_view/hud/chat_panel.hh>

#include <cstdint>

namespace wh::renderer::match_view {

class ChatBand {
public:
    // The history shown at rest, 32 cells (`cell`) down its picture.
    explicit ChatBand(std::int32_t cell);

    // The top eased toward its rest by `frames` (whole frames of the 50 Hz
    // clock since the last), twice as fast while 10 or more short; at once when
    // `snap` (the frontend's snapping slides, or the match before the frame M
    // marked). Each move marks the history to copy.
    void ease_history(std::int32_t frames, bool snap);
    // The cursor's blink: it turns with each odd count of half seconds passed,
    // or shows again (1) when the line box was redrawn (2) or more than two
    // seconds have gone by (`restart`).
    void blink(std::int32_t half_seconds, bool restart);
    // The band slides toward down while the line is open by the larger of
    // `least` (the frame's speed) and `decay` of the distance; `snap` (the
    // frontend's snapping slides) jumps. Resting where it was, it has the
    // sidebar redrawn.
    void slide(bool open, std::int32_t least, std::int32_t decay, bool snap);
    // The chat line's keys: the line opened or shut marks the history and the
    // sidebar; the history shown or shut and the lines either shows mark the
    // history.
    void opened_or_shut();

    void history_changed() { history_pending_ = true; }

    // A posted line's new top (post_history_line).
    void posted(std::int32_t top) { top_ = top; }

    // The sidebar is redrawn on every 150th frame shown or when due; true when
    // it is.
    [[nodiscard]] bool redraw_sidebar(std::int32_t frame);
    // After the panel is drawn (draw_chat_panel's cursor and copy flag).
    void drawn(const ChatPanelScreen& screen);

    [[nodiscard]] std::int32_t slide_amount() const { return slide_; }

    [[nodiscard]] std::int32_t top() const { return top_; }

    [[nodiscard]] bool history_pending() const { return history_pending_; }

    [[nodiscard]] ChatCursor typed() const { return typed_; }

    [[nodiscard]] bool sidebar_due() const { return sidebar_due_; }

private:
    std::int32_t slide_ = 0;
    std::int32_t top_ = 0;
    std::int32_t rest_ = 0;
    bool history_pending_ = false;
    ChatCursor typed_ = ChatCursor::HIDDEN;
    bool sidebar_due_ = true;         // set when the match is set up
};

}  // namespace wh::renderer::match_view
