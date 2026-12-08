// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/ui.hh>

#include <expected>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the menu's frame (pages/menu-frame.rml) names this build
// from, under the wordmark on every menu page, and the match's mark
// (pages/match-mark.rml) from, over a match.
inline constexpr std::string_view VERSION_MODEL = "version";

// The names of the WA version the match's mark shows (match_mark.hh): a
// switch, on once it is known, and its text, as "3.8.1".
inline constexpr std::string_view WA_KNOWN_VALUE = "wa_known";
inline constexpr std::string_view WA_VERSION_VALUE = "wa_version";

// The model, with `version`: this build's version_text, as "0.1.0
// (1a2b3c4d5e6f)", and `version_number`: the number alone, as "0.1.0", short
// enough to sit beside a match; and no WA version known yet. Made once,
// before a page shows.
[[nodiscard]] std::expected<void, std::string> add_version_model(rmlui::UI& ui);

}  // namespace wh::app
