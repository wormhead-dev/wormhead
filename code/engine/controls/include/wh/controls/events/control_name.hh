// SPDX-License-Identifier: GPL-3.0-or-later
// A control's name in a bindings file: a key by its position ("Left",
// "Grave", "LeftShift", "Key#E8" for a key without a name), "Mouse.Left",
// "Gamepad.South", or an axis direction ("Gamepad.LeftX-", "Gamepad.RightTrigger+").
#pragma once

#include <wh/controls/events/control.hh>

#include <optional>
#include <string>
#include <string_view>

namespace wh::controls {

[[nodiscard]] std::string control_name(Control control);
// The control of a name, letters in any case; nothing for a name no control
// has.
[[nodiscard]] std::optional<Control> control_named(std::string_view name);

}  // namespace wh::controls
