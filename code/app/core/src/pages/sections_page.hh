// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/menu/menu_page.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <expected>
#include <string>
#include <string_view>

namespace wh::app {

// The data model the menu's frame (pages/menu-frame.rml) reads the title
// line's sections from.
inline constexpr std::string_view SECTIONS_MODEL = "sections";

// The sections of `page`'s tab, in menu::sections_of's order: `sections`, a
// row a section with its `title`, the `action` that shows it and whether it
// is `page`, `shown`; and `has_sections`, whether there is a row. A tab with
// one page has none.
[[nodiscard]] rmlui::PageValues sections_values(menu::MenuPage page);

// The model, with the Game tab's sections. Made once, before a menu page
// shows.
[[nodiscard]] std::expected<void, std::string> add_sections_model(rmlui::UI& ui);

// The title line shows `page`'s tab's sections.
void show_sections(rmlui::UI& ui, menu::MenuPage page);

}  // namespace wh::app
