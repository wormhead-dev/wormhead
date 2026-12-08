// SPDX-License-Identifier: GPL-3.0-or-later
// How many engine frames a displayed frame of a match runs, as WA.exe counts
// them, for a match played here and a recording at the speed its keys set: an
// engine frame every 20 ms times the time scale over the time base, the time a
// displayed frame passes capped, and what is left of a frame kept for the next.
#pragma once

#include <cstddef>
#include <cstdint>

namespace wh::game {

class EngineTiming {
public:
    // The engine runs free at `time_base`, the settings' frame time scale, as
    // the match's setup sets the time base: the time scale is 1.0. A scale that
    // isn't above 0 is 1.0.
    explicit EngineTiming(std::int32_t time_base);

    // The engine frames due after `passed_ms` of the app's time. The time is
    // capped (capped_ms). Running free, the frames the time makes, what is
    // left kept; stepping, one of the frames allowed, none when there are
    // none left (paused), nothing kept.
    [[nodiscard]] std::size_t frames(std::uint64_t passed_ms);

    // `passed_ms` capped at a quarter of a second, or at four frames when
    // those take longer, at the speed now: the time WA.exe gives a displayed
    // frame, so that a match never races to catch up after a stall.
    [[nodiscard]] std::uint64_t capped_ms(std::uint64_t passed_ms) const;

    // The capped time in 16.16 of a 20 ms frame, the elapsed time the frame's
    // input reads.
    [[nodiscard]] std::int32_t elapsed(std::uint64_t passed_ms) const;

    // The real time, in nanoseconds, the engine frames of a displayed frame may
    // take before the rest wait for the next: three times the capped time, ten
    // times at a speed other than the match's own.
    [[nodiscard]] std::uint64_t allowance_ns(std::uint64_t passed_ms) const;

    // A digit's speed (wh::controls::PlaybackSpeed): the time scale and base,
    // and the engine runs free. What was left of a frame is the same share of
    // the new one.
    void set_speed(std::int32_t time_scale, std::int32_t time_base);

    // S (wh::controls::FrameStep): the time scale and base both 1, a frame's 20
    // ms, and one more frame allowed; from running free that is none, paused.
    void step();

    // Fast frames: what was left of a frame is dropped, so each displayed frame
    // shows a whole one.
    void drop_left() { left_ = 0; }

    // How far the time is past the last frame, 16.16 of a frame, which the
    // drawing eases toward the next; 0 while stepping.
    [[nodiscard]] std::int32_t toward_next() const;

    // Whether the speed is the one the match started at.
    [[nodiscard]] bool normal() const;

private:
    // A frame's length, in milliseconds times time_base_.
    [[nodiscard]] std::int64_t period() const;

    std::int32_t normal_base_;
    std::int32_t time_scale_;
    std::int32_t time_base_;
    // What is left toward the next frame, in milliseconds times time_base_.
    std::int64_t left_ = 0;
    // -1 running free, else the frames still allowed.
    std::int32_t allowed_ = -1;
};

}  // namespace wh::game
