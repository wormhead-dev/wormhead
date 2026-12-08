// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::Director -- the front door: what the match says it wants heard
// (wh-sim's sound cues), turned into voices on a sink. A director is one
// profile of rules; ClassicDirector (classic/classic_director.hh) is WA.exe's.
//
// Call order, per presented frame: frame() once, then presentation() once,
// then for each engine step master_volume() before sim::step(), the step's
// events through on_event() (from a sim::MatchObserver) and end_step() after
// sim::step() returns. reload() when the match reloads a snapshot (the
// instant replay).
#pragma once

#include <wh/audio/director/listener.hh>
#include <wh/audio/director/match_view.hh>
#include <wh/sim/events/match_event.hh>

namespace wh::audio {

class Director {
public:
    virtual ~Director() = default;

    // A cue of the step in progress; anything else is ignored. Only kept:
    // the match is not read until end_step.
    virtual void on_event(const sim::MatchEvent& event) = 0;
    // The step has ended: its cues are played, in order, then its queue.
    virtual void end_step(const MatchView& match) = 0;
    // A frame is presented: the master volume, the rate scale, finished
    // voices let go and the sounds heard from points re-levelled.
    virtual void frame(const MatchView& match, const Listener& listener, const AudioOptions& options) = 0;
    // A step begins: the master volume as the step sets it, the voices
    // re-levelled then, and the music's level at its share. frame() applies
    // the options' too, as the Escape menu's slider does before the frame's
    // upkeep.
    virtual void master_volume(std::int32_t volume) = 0;
    // The match's ambience update, which comes after the followed sounds'
    // update and before the frame's steps: what the match's state, as the
    // last step left it, asks to hear between steps.
    virtual void presentation(const MatchView& match) = 0;
    // The match was rebuilt from a snapshot: the manager's ambient loops
    // stop, and every object's sounds stop the way its destruction stops
    // them.
    virtual void reload() = 0;

protected:
    Director() = default;
    Director(const Director&) = default;
    Director(Director&&) = default;
    Director& operator=(const Director&) = default;
    Director& operator=(Director&&) = default;
};

}  // namespace wh::audio
