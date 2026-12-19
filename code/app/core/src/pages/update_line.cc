// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/update_line.hh>

#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <format>
#include <string>

namespace wh::app {

std::expected<void, std::string> add_update_model(rmlui::UI& ui) {
    return ui.add_model(UPDATE_MODEL, rmlui::PageValues{{"available", false},
                                                         {"latest", std::string()},
                                                         {"notice", std::string()}});
}

void show_update(rmlui::UI& ui, const std::string& latest) {
    const std::string notice = std::format("Update {} available", latest);
    for (const auto& [name, value] :
         rmlui::PageValues{{"available", true}, {"latest", latest}, {"notice", notice}}) {
        if (const auto set = ui.set_value(UPDATE_MODEL, name, value); !set) {
            spdlog::error("the menu can't show the update notice: {}", set.error());
        }
    }
}

}  // namespace wh::app
