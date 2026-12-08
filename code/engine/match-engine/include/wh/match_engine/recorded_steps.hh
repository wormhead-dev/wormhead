// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::RecordedSteps -- a match WA.exe played, as recorded inside
// it step by step (a .wasim file, wh::sim::recording), stepped with each
// step's commands and keys at WA.exe's display ticks (a
// wh::match_engine::Engine's source), so a front end draws the match's frames
// as it draws a replay's, for comparing them with WA.exe's.
//
// WA.exe's display ticks between two steps are kept: a step that came
// several display ticks after the one before is taken after as many engine
// frames without a step (WA.exe's engine held, its menu open, its replay
// paused). Where WA.exe changed its state between two steps outside the
// engine step (its instant replay's reload), the match is taken over from
// the recording there, as wh-sim's tests do, and the front end reloads as
// WA.exe's does (EngineOptions::taking_over, after_reload), with the
// replay's fade from black. A replay played fast (Space) takes its steps as
// WA.exe's engine frame does, up to 51 a frame.
#pragma once

#include <wh/match_engine/engine_options.hh>
#include <wh/match_engine/instant_replay.hh>
#include <wh/match_engine/round_end.hh>
#include <wh/sim/recording/recording.hh>
#include <wh/sim/state/match_state.hh>

#include <cstddef>
#include <cstdint>

namespace wh::match_engine {

class RecordedSteps {
public:
    // `recording` outlives the steps.
    explicit RecordedSteps(const sim::recording::Recording& recording) : recording_(&recording) {}

    // The next engine frame: HELD while display ticks before the next step
    // are still to pass, or while a reload's fade to black runs, STEPPED
    // once it is taken (the match taken over from the recording first where
    // WA.exe changed it), with up to 50 more while the replay plays fast,
    // ENDED past the last step or where a takeover's state does not read.
    // The engine's round end hears each step's commands; `options` are told
    // as the engine tells them.
    [[nodiscard]] FrameOutcome frame(sim::MatchState& match, RoundEnd& round_end, const EngineOptions& options);

    [[nodiscard]] std::size_t taken() const { return next_; }

    [[nodiscard]] std::size_t taken_over() const { return taken_over_; }

    // A takeover's state did not read: the run ended there.
    [[nodiscard]] bool failed() const { return failed_; }

    // How far the replay's fade has darkened the screen, 16.16.
    [[nodiscard]] std::int32_t replay_fade() const { return replay_fade_.amount; }

    // The frame count's offset from the display's: the fast replay's own
    // display ticks, less those a reload's fade held the engine through.
    [[nodiscard]] std::int32_t frame_count_offset() const { return frame_count_offset_; }

    // The frame the replay was asked for at.
    [[nodiscard]] std::int32_t replay_armed_frame() const { return replay_armed_frame_; }

    [[nodiscard]] const sim::recording::Recording& recording() const { return *recording_; }

private:
    // The replay's fade moves a display tick on, to black while a reload
    // waits, else back; a tick it held the engine through is left out of the
    // frame count.
    void tick_fade();
    // The step reloads the match (an instant replay's start): a takeover
    // past the first step.
    [[nodiscard]] bool reloads(std::size_t step) const;
    // The next step, the match taken over first where it says; false where
    // that state does not read.
    bool take(sim::MatchState& match, RoundEnd& round_end, const EngineOptions& options);

    const sim::recording::Recording* recording_;
    std::size_t next_ = 0;
    std::size_t taken_over_ = 0;
    std::int32_t held_ = 0;  // frames still to hold before the next step
    bool waiting_ = false;   // held_ is the next step's
    bool failed_ = false;
    ReplayFade replay_fade_;
    std::int32_t frame_count_offset_ = 0;
    std::int32_t replay_armed_frame_ = 0;
};

}  // namespace wh::match_engine
