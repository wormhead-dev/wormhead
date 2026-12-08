// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pages/scheme_window.hh>

#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

// What the page shows of `window`: `scheme_window` ("", "save" or
// "delete"), `save_name`, `save_note`, `save_refused`, `save_button` and
// `save_hint`.
[[nodiscard]] rmlui::PageValues scheme_window_values(const std::optional<SchemeWindow>& window);
void show_scheme_window(rmlui::UI& ui, const std::optional<SchemeWindow>& window);

// What the page shows of the file `scheme` is: `can_delete`, while it is one
// of the player's files, and `delete_name`, its name.
[[nodiscard]] rmlui::PageValues scheme_file_values(const game::MatchScheme& scheme);

// What the line under the name says of why it can't be a scheme's.
[[nodiscard]] std::string_view name_refusal(game::SchemeNameError error);

// What an action of the window's controls, or SAVE AS's or DELETE's, asks
// for: "scheme:save-as", "scheme:delete", "scheme:name:" and the name as it
// is typed, "scheme:save" or "scheme:save:" and the name (Enter in its box),
// "scheme:delete-file" and "scheme:cancel". None for any other action.
[[nodiscard]] std::optional<SchemeWindowAction> scheme_window_action(std::string_view action);

}  // namespace wh::app
