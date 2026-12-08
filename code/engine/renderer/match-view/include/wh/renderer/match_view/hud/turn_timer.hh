// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's turn clock, from the manager's message-3 handler:
// the game clock and, when the scheme sets one, the clock's limit and the game
// speed at the top; and, while a team is shown, the phase readout, the clock's
// box in the team's colour, the sudden-death clock and the turn's countdown.
// Each text is drawn into one of the manager's text pictures, and every record
// is a screen picture (type 1) placed from the screen's centre.
#pragma once

#include <wh/renderer/list/draw_list.hh>
#include <wh/renderer/list/record.hh>
#include <wh/renderer/match_view/text/text_image.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstdint>
#include <expected>
#include <string>

namespace wh::renderer::match_view {

// What the turn clock reads: the screen, the scheme's switches, the match's
// colours and clocks and the manager's turn state.
struct TurnTimerScene {
    std::int32_t screen_width = 0;
    std::int32_t screen_height = 0;
    // The precise clocks: the frontend's option, or a recording playing.
    bool precise = false;
    bool lowered = false;           // hud_lowered: the top texts 10 pixels lower, the phase readout shown
    bool sudden_death_clock = false;  // the scheme's sudden death clock
    bool blink_held_turn = false;   // timer_waits_for_worm: the countdown blinks off only while the turn is held
    std::int32_t clock_limit = 0;   // shown above the clock when positive
    std::int32_t clock_limit_off = 0;  // non-zero hides it
    std::int32_t speed = 0x10000;   // frame_time_scale, 16.16: shown unless 1.0
    std::uint16_t turn_time = 0;    // the scheme's turn time, seconds; from 0x8000 the countdown counts up
    std::int32_t background = 0;
    std::int32_t limit_border = 0;
    std::int32_t speed_border = 0;
    std::int32_t clock_border = 0;
    std::int32_t team_border = 0;   // the UI colour of the shown team's colour (scheme byte)
    std::int32_t match_frames = 0;
    std::int32_t between_frames = 0;  // 16.16
    std::int32_t resolution = 0;    // 2, 3 or else 4 digits after the seconds
    std::int32_t shown_team = 0;    // none when 0
    std::int32_t slide = 0;         // how far the box has slid in
    std::int32_t slide_target = 0;
    std::int32_t phase_value = 0;
    std::int32_t sudden_death_ms = 0;
    std::int32_t turn_ms = 0;
    bool retreating = false;
    std::int32_t retreat_ms = 0;
    std::int32_t current_team = 0;
    bool turn_ending = false;
    bool turn_ended = false;
    bool held = false;
    bool worm_turn_active = false;  // the current worm's turn is under way
};

// The manager's text pictures the clock draws into.
enum class TimerText : std::uint8_t {
    CLOCK,
    COUNTDOWN,
    COUNTDOWN_TENTHS,
    SUDDEN_DEATH,
    SUDDEN_DEATH_TENTHS,
    PHASE,
    CLOCK_LIMIT,
    SPEED,
};

// Where the clock's texts and its box are drawn: wh::renderer::match_view's own
// pictures or a game's text objects and box buffer.
class TurnTimerPictures {
public:
    virtual ~TurnTimerPictures() = default;
    [[nodiscard]] virtual std::expected<TextResult, TextImageError> render(TimerText text,
                                                                           const TextRequest& request) = 0;
    // The clock's box, redrawn when the shown team changes.
    [[nodiscard]] virtual renderer::IndexedSurface& box() = 0;
    [[nodiscard]] virtual renderer::ImageId box_image() const = 0;

protected:
    TurnTimerPictures() = default;
    TurnTimerPictures(const TurnTimerPictures&) = default;
    TurnTimerPictures(TurnTimerPictures&&) = default;
    TurnTimerPictures& operator=(const TurnTimerPictures&) = default;
    TurnTimerPictures& operator=(TurnTimerPictures&&) = default;
};

// What the clock keeps between frames: the team its box was last drawn for
struct TurnTimerState {
    std::int32_t box_team = 0;
};

// The turn clock's drawing.
[[nodiscard]] std::expected<void, TextImageError> draw_turn_timer(const TurnTimerScene& scene, TurnTimerState& state,
                                                                  TurnTimerPictures& pictures,
                                                                  renderer::DrawList& list);

// The box filled with `background`, a border of `border` with its inner corners
// filled in and its outer corners cleared to 0.
void draw_clock_box(renderer::IndexedSurface& box, std::int32_t background, std::int32_t border);

// The clock's precise form: hours, minutes and seconds of `frames` (50 a
// second) with 2, 3 or else 4 digits of the second's part, `between` (16.16) of
// a frame on.
[[nodiscard]] std::string precise_clock_text(std::int32_t frames, std::int32_t between, std::int32_t resolution);

// The game speed as "%1.05f" (precise) or "%1.03f", then WA.exe's 0xD7.
[[nodiscard]] std::string speed_text(std::int32_t speed, bool precise);

}  // namespace wh::renderer::match_view
