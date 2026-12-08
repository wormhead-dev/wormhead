// SPDX-License-Identifier: GPL-3.0-or-later
// A line joined the line queue (message STATUS_LINE's handler): its words and its
// place in the queue, for the frontend's message board. A full queue drops
// the line, and nothing is told.
#pragma once

#include <wh/sim/messages/status_line.hh>

#include <cstdint>

namespace wh::sim {

struct LineQueued {
    StatusLine line{};       // the message's own words
    LineText text{};        // the line's words, as keys for the frontend
    std::uint32_t slot = 0;  // its place in the queue (transient.lines)
    friend bool operator==(const LineQueued&, const LineQueued&) = default;
};

}  // namespace wh::sim
