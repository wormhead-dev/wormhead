// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/rmlui/ui.hh>
#include <wh/sdl/input/events.hh>
#include <wh/ui/input.hh>

#include <optional>
#include <string_view>

namespace wh::app {

// The class every page has while a gamepad was used last, so each hint
// shows its button (.pad-only) rather than its key (.key-only), as
// pages/menu.rcss styles them.
inline constexpr std::string_view PAD_CLASS = "pad";

// The pages' hints show the gamepad's buttons when `pad`, else the keys.
void show_hints(rmlui::UI& ui, bool pad);

// Registers the menu's <hint-glyph> caps on `ui` (accept, back, alternate,
// extra, menu, step, rs, esc, and the frame's tab/section caps).
void add_menu_hints(rmlui::UI& ui);

// Whether `event` came from a gamepad (true) or from the keyboard or the
// mouse (false). None for one that says neither: typed text, which a gamepad
// can type too through an on-screen keyboard, and the pointer moving or
// leaving, which a nudged mouse does by itself.
[[nodiscard]] std::optional<bool> from_pad(const ui::Event& event);
// A gamepad connected says the gamepad will be used: SDL connects the ones
// there are as the app starts too. One removed says neither.
[[nodiscard]] std::optional<bool> from_pad(const sdl::GamepadConnected& connected);

}  // namespace wh::app
