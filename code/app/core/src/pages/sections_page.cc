// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/sections_page.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <string>
#include <string_view>
#include <utility>

namespace wh::app {

namespace {

// How the title line names a section, and the action that shows it.
struct SectionName {
    menu::MenuPage page = menu::MenuPage::GAME;
    std::string_view title;
    std::string_view action;
};

constexpr std::array SECTION_NAMES{
    SectionName{.page = menu::MenuPage::SETTINGS_GENERAL, .title = "GENERAL", .action = "section:general"},
    SectionName{.page = menu::MenuPage::SETTINGS_DISPLAY, .title = "DISPLAY", .action = "section:display"},
    SectionName{.page = menu::MenuPage::SETTINGS_MATCH, .title = "MATCH", .action = "section:match"},
    SectionName{.page = menu::MenuPage::SETTINGS_SOUND, .title = "SOUND", .action = "section:sound"},
    SectionName{.page = menu::MenuPage::SETTINGS_CONTROLS, .title = "CONTROLS", .action = "section:controls"},
};

}  // namespace

rmlui::PageValues sections_values(menu::MenuPage page) {
    rmlui::PageRows rows;
    const auto sections = menu::sections_of(menu::tab_of(page));
    if (sections.size() > 1) {
        for (const menu::MenuPage section : sections) {
            const auto named = std::ranges::find(SECTION_NAMES, section, &SectionName::page);
            if (named == SECTION_NAMES.end()) {
                continue;
            }

            rows.push_back({{"title", std::string(named->title)},
                            {"action", std::string(named->action)},
                            {"shown", section == page}});
        }
    }

    const bool has_sections = !rows.empty();
    return {{"sections", std::move(rows)}, {"has_sections", has_sections}};
}

std::expected<void, std::string> add_sections_model(rmlui::UI& ui) {
    return ui.add_model(SECTIONS_MODEL, sections_values(menu::MenuPage::GAME));
}

void show_sections(rmlui::UI& ui, menu::MenuPage page) {
    for (const auto& [name, value] : sections_values(page)) {
        if (const auto set = ui.set_value(SECTIONS_MODEL, name, value); !set) {
            spdlog::error("the title line can't show {}: {}", name, set.error());
        }
    }
}

}  // namespace wh::app
