// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::RoundEnd -- how the engine ends a round: its end state,
// its phase and its fade, the one round end the live match and the played
// recordings share.
//
// After an engine frame's steps, with no event sink and the end state still
// playing: once the manager has seen the round over, the end state is 3, the
// phase 4 (fading) and the fade 0, and the manager hears message ROUND_END_BEGINS from
// logic version 77, which wh::sim::begin_round_end sends for the driver. Then
// each engine frame, after the frame is recorded, the fade grows by 1310 until
// a whole 1.0 is reached, then phase 5 stops the engine; no frame is shown
// after it. The palette fades with the larger of this fade and the instant
// replay's.
//
// The menu's quit (end state 1, then the end) and draw (the end, then end
// state 2) begin it too; with the end state at 1 or 2 WA.exe records no engine
// frame, so the engine takes no step.
//
// A peer's end of the match, command 22, which every recording ends with, ends
// the round too while the end state is still playing and the engine is not
// fading: when its first word is 0, 1 or 2, or its second word 0, phase 4
// begins from no fade and the end state takes the first word. Its other first
// words (3 to 9) answer the engine alone. wh::sim::step sends that command's
// 117 itself, told by LocalInput::engine_frame_held whether the end had begun
// before the step.
//
// With an event sink (a match over a network) the end does not fade at once:
// the end state is 3 and the phase 2, in which the engine waits for its peers
// to reach their round's end; its end begins phase 4 from no fade. The menu's
// quit over a network sets the end state to 1 and the phase to 3, in which the
// engine waits only until what it sends has gone; then phase 4 from no fade.
//
// Not yet WA.exe's: the end's countdown, always 0 on these paths; the end the
// match's own state asks for (6 or 8), which over a network begins phase 3
// too.
#pragma once

#include <wh/sim/command.hh>
#include <wh/sim/messages/player_command.hh>
#include <wh/sim/state/match_state.hh>

#include <cstdint>
#include <span>

namespace wh::match_engine {

// The engine's phase of the round's end.
enum class EnginePhase : std::int32_t {
    PLAYING = 0,
    WAITING = 2,  // over a network, the round is over; the peers are waited for
    LEAVING = 3,  // over a network, this machine quits; what it sends goes first
    FADING = 4,   // the round is over; the screen fades to black
    STOPPED = 5,
};

class RoundEnd {
public:
    // A step's commands as the engine dispatches them: command 22 may begin
    // the round's end.
    void heard(std::span<const sim::Command> commands);

    // After an engine frame's steps: true when it began the end because the
    // manager has seen the round over, and the driver sends the manager its
    // 117 (wh::sim::begin_round_end).
    [[nodiscard]] bool check_round_over(const sim::MatchState& match);
    // The same over a network: true when the end now waits for the peers
    // (phase 2), and the engine tells them.
    [[nodiscard]] bool check_round_over_online(const sim::MatchState& match);
    // The end of phase 2 or 3: phase 4, from no fade.
    void end_wait();

    // Each engine frame: the fade moves on, and the engine stops once it is
    // whole. False once the engine has stopped.
    bool fade_frame();

    // The menu's quit and draw (with no network).
    void quit();
    void draw();
    // The menu's quit over a network: end state 1 and phase 3.
    void quit_online();

    // How the round ends, or a peer's command 22's first word, any value.
    [[nodiscard]] sim::EndState state() const { return state_; }

    [[nodiscard]] EnginePhase phase() const { return phase_; }

    // The end waits for the peers.
    [[nodiscard]] bool waiting() const { return phase_ == EnginePhase::WAITING; }

    // This machine quits; the end waits for what it sends to go.
    [[nodiscard]] bool leaving() const { return phase_ == EnginePhase::LEAVING; }

    // The screen fades, or the engine has stopped: the round's end has begun.
    [[nodiscard]] bool ending() const { return phase_ == EnginePhase::FADING || phase_ == EnginePhase::STOPPED; }

    [[nodiscard]] bool stopped() const { return phase_ == EnginePhase::STOPPED; }

    // How far the end has faded the screen to black, 16.16.
    [[nodiscard]] std::int32_t fade() const { return fade_; }

    // Whether the engine records its frames and takes its steps: not with the
    // end state at 1 or 2.
    [[nodiscard]] bool engine_steps() const;

private:
    void begin();

    sim::EndState state_ = sim::EndState::PLAYING;
    EnginePhase phase_ = EnginePhase::PLAYING;
    std::int32_t fade_ = 0;
};

}  // namespace wh::match_engine
