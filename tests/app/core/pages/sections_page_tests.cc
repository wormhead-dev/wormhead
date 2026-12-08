// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/sections_page.hh>

#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <string>
#include <variant>
#include <vector>

using wh::app::sections_values;
using wh::menu::ChooseSection;
using wh::menu::MenuPage;
using wh::menu::MenuTab;
using wh::rmlui::PageField;
using wh::rmlui::PageRows;
using wh::rmlui::PageValue;

namespace {

const PageRows& rows_of(const wh::rmlui::PageValues& values) { return std::get<PageRows>(values.at("sections")); }

std::string text(const PageField& field) { return std::get<std::string>(field); }

}  // namespace

TEST_CASE("a tab with one page has no sections in its title line", "[app]") {
    const MenuPage page = GENERATE(MenuPage::GAME, MenuPage::REPLAYS);
    const auto values = sections_values(page);
    CHECK(rows_of(values).empty());
    CHECK(values.at("has_sections") == PageValue{false});
}

TEST_CASE("each Settings section's title line lists the tab's sections in their order, with itself shown", "[app]") {
    const auto sections = wh::menu::sections_of(MenuTab::SETTINGS);
    const std::size_t shown = GENERATE(0U, 1U, 2U, 3U, 4U);
    CAPTURE(shown);
    const auto values = sections_values(sections[shown]);
    CHECK(values.at("has_sections") == PageValue{true});

    const PageRows& rows = rows_of(values);
    REQUIRE(rows.size() == sections.size());
    std::vector<std::string> titles;
    for (std::size_t row = 0; row < rows.size(); ++row) {
        CAPTURE(row);
        titles.push_back(text(rows[row].at("title")));
        CHECK(rows[row].at("shown") == PageField{row == shown});
        // Its action shows that section.
        CHECK(wh::menu::action_named(text(rows[row].at("action"))) ==
              wh::menu::MenuAction{ChooseSection{.page = sections[row]}});
    }

    CHECK(titles == std::vector<std::string>{"GENERAL", "DISPLAY", "MATCH", "SOUND", "CONTROLS"});
}

TEST_CASE("every section of a tab with more than one page has a name in the title line", "[app]") {
    for (const MenuTab tab : wh::menu::MENU_TABS) {
        const auto sections = wh::menu::sections_of(tab);
        CAPTURE(sections.size());
        const std::size_t listed = rows_of(sections_values(sections.front())).size();
        CHECK(listed == (sections.size() > 1 ? sections.size() : 0));
    }
}
