// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <pages/welcome_shown.hh>

#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <expected>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the Welcome page (pages/welcome.rml) reads.
inline constexpr std::string_view WELCOME_MODEL = "welcome";

// The page's values: `has_folder`; `folder`, its path; `source`, "STEAM" or
// "CHOSEN"; `card_title`, what the card says of it; `has_program`,
// `has_graphics`, `has_schemes` and `recordings`, "214 recordings", what it
// holds; `unread_schemes`, why its built-in schemes don't read when it holds
// the graphics, else empty; `usable`, whether it is (FolderCheck::usable), so
// USE THIS FOLDER shows; `choose_label`, the other button's words, and
// `choose_hint`, its foot hint's; and `missed`, what the page says of a
// folder chosen that isn't usable while it kept a usable one, empty without
// one.
[[nodiscard]] rmlui::PageValues welcome_values(const WelcomeShown& shown);

// The model, with no folder, and `typing`, whether the name's field has the
// focus, so the foot says to type. Made once, before the page shows.
[[nodiscard]] std::expected<void, std::string> add_welcome_model(rmlui::UI& ui);

// The page shows `shown`, with the focus on USE THIS FOLDER when the folder
// is usable, and on the button that chooses one when not. The page is shown
// first.
void show_welcome(rmlui::UI& ui, const WelcomeShown& shown);

// The foot says to type while `typing`, and offers the folder's keys while
// not.
void show_welcome_typing(rmlui::UI& ui, bool typing);

}  // namespace wh::app
