// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/sdl/window/cursor.hh>
#include <wh/ui/input.hh>

#include <RmlUi/Core/Input.h>

#include <string_view>

namespace wh::rmlui {

[[nodiscard]] Rml::Input::KeyIdentifier rml_key(ui::Key key);
// RmlUi moves the focus by the arrows and presses what has it with Return,
// so the actions go to it as those keys. Going back and the tabs are
// KI_UNKNOWN: RmlUi has no key for them.
[[nodiscard]] Rml::Input::KeyIdentifier rml_key(ui::UIAction action);
// RmlUi's KM_ flags, ORed together.
[[nodiscard]] int rml_modifiers(const ui::Modifiers& modifiers);
// 0 left, 1 right, 2 middle, then the side buttons.
[[nodiscard]] int rml_button(ui::PointerButton button);
// The cursor RCSS's `cursor` property names; the arrow for a name it doesn't
// know.
[[nodiscard]] sdl::CursorShape cursor_shape(std::string_view name);

}  // namespace wh::rmlui
