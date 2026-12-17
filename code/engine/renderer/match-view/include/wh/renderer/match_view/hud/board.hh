// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's message board and instant-replay clock, from the
// manager's message-3 handler: the board's current line at the top of the
// screen, faded by the board's own fade and pushed down while the replay clock
// slides in; and, while it does, the replay's "R" and the time left until the
// frame the replay was armed at. Both texts are drawn into the manager's text
// pictures; their records are screen pictures (type 1), the "R" a screen sprite
// (type 4).
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/match_view/text/text_image.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::renderer::match_view {

// The manager's text pictures these draw into: the board's line, the replay
// clock, and WORMHEAD's round status and zone warning.
enum class LineText : std::uint8_t {
    BOARD,
    REPLAY_CLOCK,
    WORMHEAD_PHASE,
    WORMHEAD_ZONE,
};

class BoardPictures {
public:
    virtual ~BoardPictures() = default;
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(LineText text,
                                                                           const TextRequest& request) = 0;
    // The picture starts afresh (TextImage::restart).
    virtual void restart(LineText text) = 0;

protected:
    BoardPictures() = default;
    BoardPictures(const BoardPictures&) = default;
    BoardPictures(BoardPictures&&) = default;
    BoardPictures& operator=(const BoardPictures&) = default;
    BoardPictures& operator=(BoardPictures&&) = default;
};

struct BoardScene {
    bool showing = false;        // the board's state is not 0
    std::string text;            // the line shown
    std::int32_t slot = 0;       // its font slot
    bool team_only = false;      // shown only while its team is...
    bool team_shown = false;     // ...seen on this machine
    std::int32_t fade = 0;       // 16.16: the text's alpha
    std::int32_t background = 0;
    std::int32_t border = 0;
    std::int32_t screen_height = 0;
    std::int32_t replay_slide = 0;   // 16.16: 0 hidden, 1.0 in place
    // The board took a line since the last frame on a drawn match: its picture
    // starts afresh (as the board's state goes from 0 to 1).
    bool line_started = false;
};

struct ReplayClockScene {
    std::int32_t replay_slide = 0;
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    std::int32_t blink = 0;          // the "R"'s animation, a frame every 25
    std::int32_t match_frames = 0;
    std::int32_t replay_end = 0;     // the frame the replay was armed at
    std::int32_t background = 0;
    std::int32_t border = 0;
};

// The board's message RENDER, for its line.
[[nodiscard]] std::expected<void, TextImageError> draw_board(const BoardScene& scene, BoardPictures& pictures,
                                                             renderer::DrawList& list);

// The board's message RENDER, for its box.
[[nodiscard]] std::expected<void, TextImageError> draw_replay_clock(const ReplayClockScene& scene,
                                                                    BoardPictures& pictures, renderer::DrawList& list);

// The replay clock's text: minutes, seconds and hundredths left, its
// leading zeros of the minutes (and then of the seconds, the colon turned
// to ';') shown as dashes.
[[nodiscard]] std::string replay_clock_text(std::int32_t match_frames, std::int32_t replay_end);

}  // namespace wh::renderer::match_view
