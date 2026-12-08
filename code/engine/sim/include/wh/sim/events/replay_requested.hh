// SPDX-License-Identifier: GPL-3.0-or-later
// The turn's instant replay, as a live engine hears of it.
#pragma once

namespace wh::sim {

// The sync point found the replay asked for with no replay playing and the
// turn's snapshot handed over to it (both flags clear), in a match this
// machine plays rather than a recording. The engine arms the reload of the
// snapshot when its landscape can be put back as it was, and the step clears
// the request.
struct ReplayRequested {
    friend bool operator==(const ReplayRequested&, const ReplayRequested&) = default;
};

}  // namespace wh::sim
