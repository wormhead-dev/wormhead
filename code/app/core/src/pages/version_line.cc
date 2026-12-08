// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/version_line.hh>

#include <wh/app/version.hh>
#include <wh/rmlui/page_values.hh>

#include <string>

namespace wh::app {

std::expected<void, std::string> add_version_model(rmlui::UI& ui) {
    const Version version = build_version();
    return ui.add_model(VERSION_MODEL, rmlui::PageValues{{"version", version_text(version)},
                                                         {"version_number", std::string(version.number)},
                                                         {std::string(WA_KNOWN_VALUE), false},
                                                         {std::string(WA_VERSION_VALUE), std::string()}});
}

}  // namespace wh::app
