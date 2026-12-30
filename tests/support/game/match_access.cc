// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/match_access.hh>

#include <match/match_play.hh>
#include <rounds/round_flow.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>

#include <cstdint>
#include <string>

namespace wh::game::test {

RoundFlow& MatchAccess::rounds(Match& match) { return match.playing_->rounds; }

const RoundFlow& MatchAccess::rounds(const Match& match) { return match.playing_->rounds; }

void MatchAccess::advance_frame(Match& match, std::uint64_t now_ms, controls::Devices& devices) {
    match.advance_frame(now_ms, devices);
}

std::uint32_t MatchAccess::frame_number(const Match& match) { return match.playing_->engine.match().data.frame.frame; }

const std::string& MatchAccess::wormhead_phase(const Match& match) { return match.wormhead_phase(); }

}  // namespace wh::game::test
