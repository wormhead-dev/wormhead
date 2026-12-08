// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/rounds_played.hh>

#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>

#include <algorithm>
#include <cstdint>

namespace wh::app {

std::int32_t scheme_wins_needed(const game::MatchScheme& scheme) {
    // The byte as WA.exe reads it, signed: none up to 0.
    const auto wins = static_cast<std::int8_t>(scheme.quick_option(match_setup::QuickOption::WINS));
    return std::max<std::int32_t>(wins, 0);
}

}  // namespace wh::app
