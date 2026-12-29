// SPDX-License-Identifier: GPL-3.0-or-later
// What the tests of a match's rounds reach that the app doesn't: a play-out
// on a match that no session feeds, and a frame without the rounds driven
// around it.
#pragma once

#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>

struct wh::game::test::MatchAccess {
    // A round's play-out on a match that no session feeds: the test hands it
    // the round's inputs, as its session hands them to an online match.
    [[nodiscard]] static std::expected<void, std::string> play_out(Match& match, const RoundInputs& inputs,
                                                                   std::size_t round = 0) {
        return match.play_out(inputs, round);
    }

    [[nodiscard]] static bool play_out_done(const Match& match) { return match.play_out_done(); }

    // A displayed frame of a match whose rounds the test drives itself: it
    // starts, finishes and submits each recording by hand.
    static void advance_frame(Match& match, std::uint64_t now_ms, controls::Devices& devices) {
        match.advance_frame(now_ms, devices);
    }
};
