// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/match_access.hh>

#include <wh/controls/devices/devices.hh>
#include <wh/game/match/match.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>

namespace wh::game::test {

std::expected<void, std::string> MatchAccess::play_out(Match& match, const RoundInputs& inputs, std::size_t round) {
    return match.play_out(inputs, round);
}

bool MatchAccess::play_out_done(const Match& match) { return match.play_out_done(); }

void MatchAccess::advance_frame(Match& match, std::uint64_t now_ms, controls::Devices& devices) {
    match.advance_frame(now_ms, devices);
}

const std::string& MatchAccess::wormhead_phase(const Match& match) { return match.wormhead_phase(); }

}  // namespace wh::game::test
