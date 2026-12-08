// SPDX-License-Identifier: GPL-3.0-or-later
// A binding set as text, for the user's settings and the tests:
//
//     # comments start a line
//     [match]
//     jump = Return, KpEnter, Gamepad.South
//     fire = Space
//     [chat]
//     text_paste = Shift+NoCtrl+NoAlt+Insert, NoShift+Ctrl+NoAlt+V
//
// A section names a context (context_name); its lines bind that context's
// actions (action_name) to triggers in the order they are tested. A trigger is
// a control (control_name) after the modifiers it needs: Shift, Ctrl, Alt for
// down, NoShift, NoCtrl, NoAlt for up. An action with nothing after "=" is
// unbound; an action the text does not mention is unbound too. Names may be
// written in any case.
#pragma once

#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/bindings_error.hh>
#include <wh/controls/actions/trigger.hh>

#include <expected>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::controls {

[[nodiscard]] std::expected<BindingSet, BindingsError> parse_bindings(std::string_view text);
// Every context that has actions, every action, in their order; parsing the
// text gives the set back.
[[nodiscard]] std::string print_bindings(const BindingSet& set);
[[nodiscard]] std::string trigger_text(const Trigger& trigger);
// One action's triggers as its line has them after the "=" ("Return,
// Gamepad.South"; nothing for none), and back: an error's line is 1 and its
// column counts in `text`.
[[nodiscard]] std::expected<std::vector<Trigger>, BindingsError> parse_triggers(std::string_view text);
[[nodiscard]] std::string triggers_text(std::span<const Trigger> triggers);

}  // namespace wh::controls
