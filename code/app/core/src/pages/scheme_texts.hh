// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/game/schemes/match_scheme.hh>
#include <wh/rmlui/page_values.hh>

namespace wh::app {

// What a page shows of `scheme`: `scheme_name`; `scheme_builtin`, false
// once it is user-defined, for Match setup's "Built in"; and each quick
// option's value as its stepper shows it, by its name: `turn_time` ("45 s",
// or "Infinite"), `round_time` ("15 min", or "30 s" below 0), `wins`,
// `worm_select` ("Off", "On" or "Random"), `worm_energy` and
// `placing_worms` ("Automatic" or "Manual").
[[nodiscard]] rmlui::PageValues scheme_values(const game::MatchScheme& scheme);
// The same values with no scheme to show: each text empty, and
// `scheme_builtin` false.
[[nodiscard]] rmlui::PageValues no_scheme_values();

}  // namespace wh::app
