// SPDX-License-Identifier: GPL-3.0-or-later
#include <support/shown_words.hh>

#include <wh/rmlui/ui.hh>

#include <optional>
#include <string>
#include <string_view>

struct wh::rmlui::test::UIAccess {
    [[nodiscard]] static std::optional<std::string> text_of(const UI& ui, std::string_view name, std::string_view id) {
        return ui.text_of(name, id);
    }

    [[nodiscard]] static std::optional<std::string> cursor_of(const UI& ui, std::string_view name,
                                                              std::string_view id) {
        return ui.cursor_of(name, id);
    }
};

namespace wh::rmlui::test {

std::optional<std::string> shown_words(const UI& ui, std::string_view name, std::string_view id) {
    return UIAccess::text_of(ui, name, id);
}

std::optional<std::string> shown_cursor(const UI& ui, std::string_view name, std::string_view id) {
    return UIAccess::cursor_of(ui, name, id);
}

}  // namespace wh::rmlui::test
