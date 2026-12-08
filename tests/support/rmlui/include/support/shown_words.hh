// SPDX-License-Identifier: GPL-3.0-or-later
// The words an element of a page the UI shows shows, and the cursor over it,
// so a page's test checks what the player reads and sees, not only the
// values its model was given.
#pragma once

#include <wh/rmlui/ui.hh>

#include <optional>
#include <string>
#include <string_view>

namespace wh::rmlui::test {

// The words the element `id` names on the page shown by `name` shows, as the
// last update laid it out: the text of each element in it that the style
// doesn't take out (display: none), a space between two. None without such
// an element, or for one the page's style takes out.
[[nodiscard]] std::optional<std::string> shown_words(const UI& ui, std::string_view name, std::string_view id);

// The RCSS name of the cursor over that element, as its style and the
// elements around it give it ("wait", "pointer"), the system's arrow when
// empty. None as shown_words has none.
[[nodiscard]] std::optional<std::string> shown_cursor(const UI& ui, std::string_view name, std::string_view id);

}  // namespace wh::rmlui::test
