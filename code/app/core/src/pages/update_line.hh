// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/ui.hh>

#include <expected>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the update notice reads (pages/menu-frame.rml and
// pages/settings-general.rml): `available`, whether a newer release exists;
// `latest`, its version as "0.2.1"; and `notice`, the line the menu shows.
inline constexpr std::string_view UPDATE_MODEL = "update";

// The model, with no update known yet. Made once, before a page shows.
[[nodiscard]] std::expected<void, std::string> add_update_model(rmlui::UI& ui);

// A newer release `latest` was found: the menu's notice names it.
void show_update(rmlui::UI& ui, const std::string& latest);

}  // namespace wh::app
