// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/prepare_settings.hh>

#include <wh/sim/setup/alliance_order.hh>
#include <wh/sim/setup/alliance_weapon_rows.hh>
#include <wh/sim/setup/scheme_expansion.hh>
#include <wh/sim/setup/team_selection.hh>
#include <wh/sim/setup/worker_stores.hh>

#include <cstdint>
#include <expected>

namespace wh::sim::setup {

std::expected<PreMatch, SetupStop> prepare_settings(const MatchRequest& request) {
    PreMatch match = begin_pre_match(request);
    if (auto built = build_teams_and_scheme(request, match); !built) {
        return std::unexpected(built.error());
    }

    if (auto expanded = expand_scheme(request, match); !expanded) {
        return std::unexpected(expanded.error());
    }

    // The alliance draw divides by the alliances, which with no team are
    // none.
    const std::uint16_t mode = request.alliances.mode;
    if (match.settings.alliance_count == 0 && (mode == 0 || mode == 0xFFFF)) {
        return std::unexpected(SetupStop{SetupBlocker::REFUSED_BY_WA, "the alliance draw with no alliance"});
    }

    apply_alliance_order(request, match);
    rebuild_alliance_weapon_rows(request, match);
    roll_match_seed(match);
    return match;
}

}  // namespace wh::sim::setup
