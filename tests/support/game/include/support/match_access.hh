// SPDX-License-Identifier: GPL-3.0-or-later
// The tests' way into a match in the app, for what the app itself doesn't
// reach: the match's rounds of simultaneous turns, a frame without the rounds
// driven around it, the match's frame count and water level, and the line of
// WORMHEAD's own that a match shows.
#pragma once

#include <rounds/round_flow.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>

#include <cstdint>
#include <string>

struct wh::game::test::MatchAccess {
    // The match's rounds: the recording stage, the round's exchange and the
    // play-out. A test starts, finishes, submits or plays out a round through
    // them, and asks them where a round is.
    [[nodiscard]] static RoundFlow& rounds(Match& match);
    [[nodiscard]] static const RoundFlow& rounds(const Match& match);

    // A displayed frame of a match whose rounds the test drives itself: it
    // starts, finishes and submits each recording by hand.
    static void advance_frame(Match& match, std::uint64_t now_ms, controls::Devices& devices);

    // The match's own frame count, which an instant replay takes back to the
    // turn's start.
    [[nodiscard]] static std::uint32_t frame_number(const Match& match);

    // How far down the map the match's water is, in pixels.
    [[nodiscard]] static std::int32_t water_level(const Match& match);

    // WORMHEAD's line as the match's frames show it.
    [[nodiscard]] static const std::string& wormhead_phase(const Match& match);
};
