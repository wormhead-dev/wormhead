// SPDX-License-Identifier: GPL-3.0-or-later
// The network session's queue goes out now, as a match over a network asks
// of its engine.
#pragma once

namespace wh::sim {

// A turn starts in a match over a network: the session sends what waits in
// its outbound queue at once and starts its countdown over
// (the session's drain, its countdown at 100).
struct SessionDrain {
    friend bool operator==(const SessionDrain&, const SessionDrain&) = default;
};

}  // namespace wh::sim
