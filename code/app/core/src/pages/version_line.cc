// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/version_line.hh>

#include <wh/app/version.hh>
#include <wh/rmlui/page_values.hh>

#include <spdlog/spdlog.h>

#include <cstddef>
#include <string>
#include <string_view>

namespace wh::app {

namespace {

// The menu's bar has room for a version of this many characters; a longer
// one is shortened for the notice.
constexpr std::size_t MOST_SHOWN_CHARACTERS = 11;

std::string shown_version(const std::string& latest) {
    static constexpr std::string_view CUT = "...";
    if (latest.size() <= MOST_SHOWN_CHARACTERS) {
        return latest;
    }

    return latest.substr(0, MOST_SHOWN_CHARACTERS - CUT.size()) + std::string(CUT);
}

}  // namespace

std::expected<void, std::string> add_version_model(rmlui::UI& ui) {
    const Version version = build_version();
    return ui.add_model(VERSION_MODEL, rmlui::PageValues{{"version", version_text(version)},
                                                         {"version_number", std::string(version.number)},
                                                         {std::string(WA_KNOWN_VALUE), false},
                                                         {std::string(WA_VERSION_VALUE), std::string()},
                                                         {std::string(UPDATE_AVAILABLE_VALUE), false},
                                                         {std::string(UPDATE_VERSION_VALUE), std::string()}});
}

void show_update(rmlui::UI& ui, const std::string& latest) {
    const rmlui::PageValues shown{{std::string(UPDATE_AVAILABLE_VALUE), true},
                                  {std::string(UPDATE_VERSION_VALUE), shown_version(latest)}};
    for (const auto& [name, value] : shown) {
        if (const auto set = ui.set_value(VERSION_MODEL, name, value); !set) {
            spdlog::error("the menu can't show the update notice: {}", set.error());
        }
    }
}

}  // namespace wh::app
