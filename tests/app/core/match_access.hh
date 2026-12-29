// SPDX-License-Identifier: GPL-3.0-or-later
// The app's tests' way into a match: the line of WORMHEAD's own that it shows.
#pragma once

#include <wh/game/match/match.hh>

#include <string>

struct wh::game::test::MatchAccess {
    [[nodiscard]] static const std::string& wormhead_phase(const Match& match) { return match.wormhead_phase(); }
};
