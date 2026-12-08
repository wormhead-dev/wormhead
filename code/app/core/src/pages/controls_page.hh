// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <controls/control_asked.hh>

#include <wh/controls/actions/binding_set.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <optional>
#include <string_view>

namespace wh::app {

// What the Controls section (pages/settings-controls.rml) shows of
// `bindings`, in the Settings sections' model: `match_controls`,
// `panel_controls`, `screen_controls`, `replay_controls` and
// `chat_controls`, a row each of control_rows' for the match, the open
// weapon panel, the screen, a replay and the chat, with its `name`; `keys` and `pad`, its controls as row_text names
// them, or, for the column `asked`, what to press; their
// actions, `keys_action` and `pad_action`, empty for a column that can't be
// changed; and `keys_asked` and `pad_asked`, whether the column is the one
// asked. Then `controls_asked`, whether a column is, `asked_pad`, whether it
// is the gamepad's, `asked_stick`, whether it is a stick's row,
// `asked_held`, whether its row's keys keep the Shift, Ctrl and Alt held
// with them, and `asked_name`, its row's name.
[[nodiscard]] rmlui::PageValues controls_values(const controls::BindingSet& bindings,
                                                std::optional<ControlAsked> asked);

// The controls as they are now, for the Controls section to show.
void show_controls(rmlui::UI& ui, const controls::BindingSet& bindings, std::optional<ControlAsked> asked);

// The column a press of one of the section's rows asks a new control for;
// none for any other action.
[[nodiscard]] std::optional<ControlAsked> control_asked(std::string_view action);

// Whether `action` is a press of the section's Reset controls button.
[[nodiscard]] bool controls_reset_pressed(std::string_view action);

}  // namespace wh::app
