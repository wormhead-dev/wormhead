// SPDX-License-Identifier: GPL-3.0-or-later
// Whoever watches a match from outside it: the tests and tools that trace its
// messages, and a frontend that presents it. wh-sim tells an observer what
// happens as it happens, inside step(), and never asks it anything, so a match
// plays the same with any observer or none. Each hook does nothing unless
// overridden; none may throw or reach back into the match.
#pragma once

#include <wh/sim/command.hh>
#include <wh/sim/events/match_event.hh>
#include <wh/sim/messages/message.hh>
#include <wh/sim/stage/object_id.hh>

namespace wh::sim {

class MatchObserver {
public:
    virtual ~MatchObserver() = default;

    // An object is about to handle a message (Stage::deliver), in the order
    // the match delivers. The payload lives only for the call.
    virtual void delivered(ObjectId, const Message&) noexcept {}

    // What the match just did, once, where WA.exe does it, before what it
    // causes. The event is a value; read the match's state after step()
    // returns, never during.
    virtual void on_event(const MatchEvent&) noexcept {}

    // A command the engine keeps of the step, pushed to the instant replay's
    // log while the turn's snapshot is kept and to the recording's queue
    // while the match is recorded and no replay plays: each command of the
    // queue the manager took, the announcement a step starts with (23), the
    // kept quits (43), and the engine's own frame as END_OF_INPUT (108),
    // which the log keeps as a frame. The command lives only for the call.
    virtual void pushed(const Command&) noexcept {}

protected:
    MatchObserver() = default;
    MatchObserver(const MatchObserver&) = default;
    MatchObserver(MatchObserver&&) = default;
    MatchObserver& operator=(const MatchObserver&) = default;
    MatchObserver& operator=(MatchObserver&&) = default;
};

}  // namespace wh::sim
