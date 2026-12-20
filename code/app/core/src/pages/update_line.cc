// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/update_line.hh>

#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <format>
#include <string>

namespace wh::app {

namespace {

// The menu's bar has room for a version of this many characters; a longer
// one is shortened for the notice, while comparison still uses the whole.
constexpr std::size_t MOST_SHOWN_CHARACTERS = 11;

std::string shown_version(const std::string& latest) {
    if (latest.size() <= MOST_SHOWN_CHARACTERS) {
        return latest;
    }
    return latest.substr(0, MOST_SHOWN_CHARACTERS - 3) + "...";
}

}  // namespace

std::expected<void, std::string> add_update_model(rmlui::UI& ui) {
    return ui.add_model(UPDATE_MODEL,
                        rmlui::PageValues{{"available", false}, {"latest", std::string()}, {"notice", std::string()}});
}

void show_update(rmlui::UI& ui, const std::string& latest) {
    const std::string notice = std::format("Update {} available", shown_version(latest));
    for (const auto& [name, value] : rmlui::PageValues{{"available", true}, {"latest", latest}, {"notice", notice}}) {
        if (const auto set = ui.set_value(UPDATE_MODEL, name, value); !set) {
            spdlog::error("the menu can't show the update notice: {}", set.error());
        }
    }
}

}  // namespace wh::app
