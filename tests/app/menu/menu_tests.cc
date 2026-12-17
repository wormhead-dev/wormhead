// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/menu/menu.hh>
#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>

using wh::menu::ChangeGameFolder;
using wh::menu::ChooseSection;
using wh::menu::ChooseTab;
using wh::menu::GoBack;
using wh::menu::Menu;
using wh::menu::MENU_TABS;
using wh::menu::MenuPage;
using wh::menu::MenuRequest;
using wh::menu::MenuTab;
using wh::menu::NextSection;
using wh::menu::NextTab;
using wh::menu::OpenAddTeam;
using wh::menu::OpenHostGame;
using wh::menu::OpenJoinGame;
using wh::menu::OpenLobby;
using wh::menu::OpenMapEditor;
using wh::menu::OpenMapLibrary;
using wh::menu::OpenMatchSetup;
using wh::menu::OpenSchemeRules;
using wh::menu::OpenSchemeWeapons;
using wh::menu::OpenTeamEditor;
using wh::menu::OpenTeams;
using wh::menu::page_of;
using wh::menu::PreviousSection;
using wh::menu::PreviousTab;
using wh::menu::Quit;
using wh::menu::sections_of;
using wh::menu::SetWindow;
using wh::menu::tab_index;
using wh::menu::tab_of;
using wh::menu::UseFoundFolder;

namespace {

constexpr std::array ALL_PAGES{
    MenuPage::GAME,           MenuPage::REPLAYS,        MenuPage::SETTINGS_GENERAL, MenuPage::SETTINGS_DISPLAY,
    MenuPage::SETTINGS_MATCH, MenuPage::SETTINGS_SOUND, MenuPage::SETTINGS_CONTROLS};

// A menu on `page`, chosen as a section.
Menu menu_on(MenuPage page) {
    Menu menu;
    CHECK(menu.apply(ChooseSection{.page = page}) == MenuRequest::NONE);
    REQUIRE(menu.page() == page);
    return menu;
}

}  // namespace

TEST_CASE("every tab opens a page under it", "[menu]") {
    const MenuTab tab = GENERATE(from_range(MENU_TABS));
    CHECK(tab_of(page_of(tab)) == tab);
}

TEST_CASE("the tabs open their own pages", "[menu]") {
    CHECK(page_of(MenuTab::GAME) == MenuPage::GAME);
    CHECK(page_of(MenuTab::REPLAYS) == MenuPage::REPLAYS);
    CHECK(page_of(MenuTab::SETTINGS) == MenuPage::SETTINGS_GENERAL);
}

TEST_CASE("a tab's sections start with the page it opens, and are all under it", "[menu]") {
    const MenuTab tab = GENERATE(from_range(MENU_TABS));
    const auto sections = sections_of(tab);
    REQUIRE_FALSE(sections.empty());
    CHECK(sections.front() == page_of(tab));
    CHECK(std::ranges::all_of(sections, [tab](MenuPage page) { return tab_of(page) == tab; }));
}

TEST_CASE("every page is a section of its tab once", "[menu]") {
    const MenuPage page = GENERATE(from_range(ALL_PAGES));
    CHECK(std::ranges::count(sections_of(tab_of(page)), page) == 1);
}

TEST_CASE("a tab with one section stays on it for the next and the previous section", "[menu]") {
    const MenuPage from = GENERATE(MenuPage::GAME, MenuPage::REPLAYS);
    Menu menu = menu_on(from);
    REQUIRE(sections_of(tab_of(from)).size() == 1);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == from);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == from);
}

TEST_CASE("the Settings tab's sections are General, Display, Match, Sound and Controls, and go round", "[menu]") {
    Menu menu = menu_on(MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_DISPLAY);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_MATCH);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_SOUND);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_SOUND);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_MATCH);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_DISPLAY);
}

TEST_CASE("a section chosen opens its page from any page, and its own tab chosen stays on it", "[menu]") {
    const MenuPage from = GENERATE(from_range(ALL_PAGES));
    const MenuPage section = GENERATE(from_range(ALL_PAGES));
    Menu menu = menu_on(from);
    CHECK(menu.apply(ChooseSection{.page = section}) == MenuRequest::NONE);
    CHECK(menu.page() == section);
    CHECK(menu.apply(ChooseTab{.tab = tab_of(section)}) == MenuRequest::NONE);
    CHECK(menu.page() == section);
}

TEST_CASE("the menu opens on the Game page", "[menu]") { CHECK(Menu().page() == MenuPage::GAME); }

TEST_CASE("a tab chosen from another tab's page opens its first section, before it was left", "[menu]") {
    const MenuPage from = GENERATE(from_range(ALL_PAGES));
    const MenuTab tab = GENERATE(from_range(MENU_TABS));
    Menu menu = menu_on(from);
    CHECK(menu.apply(ChooseTab{.tab = tab}) == MenuRequest::NONE);
    CHECK(menu.page() == (tab_of(from) == tab ? from : page_of(tab)));
}

TEST_CASE("a tab's index is its place in the tab bar", "[menu]") {
    for (std::size_t place = 0; place < MENU_TABS.size(); ++place) {
        CHECK(tab_index(MENU_TABS.at(place)) == place);
    }
}

TEST_CASE("a tab left keeps its page, which choosing it again opens, with its way back", "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    CHECK(menu.apply(OpenAddTeam{}) == MenuRequest::LIST_SAVED_TEAMS);
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    REQUIRE(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::REPLAYS);
    CHECK(menu.page_in(MenuTab::GAME) == MenuPage::TEAM_EDITOR);
    CHECK(menu.page_in(MenuTab::REPLAYS) == MenuPage::REPLAYS);
    CHECK(menu.page_in(MenuTab::SETTINGS) == MenuPage::SETTINGS_GENERAL);

    CHECK(menu.apply(ChooseTab{.tab = MenuTab::SETTINGS}) == MenuRequest::NONE);
    CHECK(menu.apply(ChooseSection{.page = MenuPage::SETTINGS_SOUND}) == MenuRequest::NONE);
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);

    // The tabs' keys go back to them as they were left too.
    CHECK(menu.apply(PreviousTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_SOUND);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
}

TEST_CASE("back on another tab's page goes to the Game tab as it was left, then along its way back", "[menu]") {
    const MenuPage other = GENERATE(MenuPage::REPLAYS, MenuPage::SETTINGS_GENERAL, MenuPage::SETTINGS_SOUND);
    CAPTURE(other);
    Menu menu(MenuPage::TEAMS);
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(menu.apply(ChooseSection{.page = other}) == MenuRequest::NONE);
    REQUIRE(menu.page() == other);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAMS);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
    // The tab left keeps its own page.
    CHECK(menu.page_in(tab_of(other)) == other);
}

TEST_CASE("a tab forgotten opens its first page again, and the tab shown keeps its page", "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    menu.forget(MenuTab::GAME);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page_in(MenuTab::GAME) == MenuPage::MATCH_SETUP);
    menu.forget(MenuTab::GAME);
    CHECK(menu.page_in(MenuTab::GAME) == MenuPage::GAME);
    CHECK(menu.apply(PreviousTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("the next tab is the one to the right, and the first after the last", "[menu]") {
    Menu menu;
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::REPLAYS);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("the previous tab is the one to the left, and the last before the first", "[menu]") {
    Menu menu;
    CHECK(menu.apply(PreviousTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(PreviousTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::REPLAYS);
    CHECK(menu.apply(PreviousTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("back goes to the Game page, and does nothing on it", "[menu]") {
    const MenuPage from = GENERATE(from_range(ALL_PAGES));
    Menu menu = menu_on(from);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("quit asks the app to quit, and leaves the page as it is", "[menu]") {
    Menu menu = menu_on(MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(Quit{}) == MenuRequest::QUIT);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
}

TEST_CASE("changing the game folder asks for the folder dialog, and leaves the page as it is", "[menu]") {
    Menu menu = menu_on(MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(ChangeGameFolder{}) == MenuRequest::CHOOSE_GAME_FOLDER);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
}

TEST_CASE("the window's choices ask for fullscreen or to leave it, and leave the page as it is", "[menu]") {
    Menu menu = menu_on(MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(SetWindow{.fullscreen = true}) == MenuRequest::ENTER_FULLSCREEN);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(menu.apply(SetWindow{.fullscreen = false}) == MenuRequest::LEAVE_FULLSCREEN);
    CHECK(menu.page() == MenuPage::SETTINGS_GENERAL);
}

TEST_CASE("the Welcome page is under the Game tab, and no tab's section", "[menu]") {
    CHECK(tab_of(MenuPage::WELCOME) == MenuTab::GAME);
    const MenuTab tab = GENERATE(from_range(MENU_TABS));
    CHECK(std::ranges::count(sections_of(tab), MenuPage::WELCOME) == 0);
}

TEST_CASE("a menu made on the Welcome page opens on it", "[menu]") {
    CHECK(Menu(MenuPage::WELCOME).page() == MenuPage::WELCOME);
}

TEST_CASE("on the Welcome page the tabs, the sections and back stay on it", "[menu]") {
    const auto [name, action] = GENERATE(table<std::string, wh::menu::MenuAction>({
        {"a tab chosen", ChooseTab{.tab = MenuTab::SETTINGS}},
        {"the previous tab", PreviousTab{}},
        {"the next tab", NextTab{}},
        {"the previous section", PreviousSection{}},
        {"the next section", NextSection{}},
        {"a section chosen", ChooseSection{.page = MenuPage::SETTINGS_SOUND}},
        {"back", GoBack{}},
    }));
    CAPTURE(name);
    Menu menu(MenuPage::WELCOME);
    CHECK(menu.apply(action) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::WELCOME);
}

TEST_CASE("on the Welcome page quitting and choosing the folder are asked of the app", "[menu]") {
    Menu menu(MenuPage::WELCOME);
    CHECK(menu.apply(Quit{}) == MenuRequest::QUIT);
    CHECK(menu.apply(ChangeGameFolder{}) == MenuRequest::CHOOSE_GAME_FOLDER);
    CHECK(menu.page() == MenuPage::WELCOME);
}

TEST_CASE("the folder found is used from the Welcome page alone", "[menu]") {
    Menu welcome(MenuPage::WELCOME);
    CHECK(welcome.apply(UseFoundFolder{}) == MenuRequest::USE_FOUND_FOLDER);
    CHECK(welcome.page() == MenuPage::WELCOME);

    const MenuPage page = GENERATE(from_range(ALL_PAGES));
    CAPTURE(page);
    Menu elsewhere = menu_on(page);
    CHECK(elsewhere.apply(UseFoundFolder{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == page);
}

TEST_CASE("PLAY on the Game page opens Match setup, under the Game tab and no section of it", "[menu]") {
    Menu menu;
    CHECK(menu.apply(OpenMatchSetup{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);
    CHECK(tab_of(MenuPage::MATCH_SETUP) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::MATCH_SETUP) == 0);
    // Its tab chosen keeps it, and back goes to the Game page.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("PLAY does nothing on another page", "[menu]") {
    const MenuPage page = GENERATE(MenuPage::REPLAYS, MenuPage::SETTINGS_SOUND, MenuPage::WELCOME);
    CAPTURE(page);
    Menu menu(page);
    CHECK(menu.apply(OpenMatchSetup{}) == MenuRequest::NONE);
    CHECK(menu.page() == page);
}

TEST_CASE("on Match setup the sections stay on it, and the tabs leave it", "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);
    CHECK(menu.apply(NextTab{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::REPLAYS);
}

TEST_CASE("Add a team opens from Match setup with the saved teams, under the Game tab, and back goes to Match setup",
          "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    CHECK(menu.apply(OpenAddTeam{}) == MenuRequest::LIST_SAVED_TEAMS);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
    CHECK(tab_of(MenuPage::ADD_TEAM) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::ADD_TEAM) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("the Team editor opens from Add a team, under the Game tab, and back goes to Add a team", "[menu]") {
    Menu menu(MenuPage::ADD_TEAM);
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(tab_of(MenuPage::TEAM_EDITOR) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::TEAM_EDITOR) == 0);
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
}

TEST_CASE("Edit teams opens Your teams from the Game page, under the Game tab, and back goes to it", "[menu]") {
    Menu menu;
    CHECK(menu.apply(OpenTeams{}) == MenuRequest::LIST_SAVED_TEAMS);
    CHECK(menu.page() == MenuPage::TEAMS);
    CHECK(tab_of(MenuPage::TEAMS) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::TEAMS) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAMS);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("Edit teams does nothing from a page other than the Game page", "[menu]") {
    const MenuPage page = GENERATE(MenuPage::REPLAYS, MenuPage::MATCH_SETUP, MenuPage::ADD_TEAM, MenuPage::TEAMS,
                                   MenuPage::TEAM_EDITOR, MenuPage::WELCOME);
    CAPTURE(page);
    Menu menu(page);
    CHECK(menu.apply(OpenTeams{}) == MenuRequest::NONE);
    CHECK(menu.page() == page);
}

TEST_CASE("the Team editor opened from Your teams goes back to Your teams", "[menu]") {
    Menu menu(MenuPage::TEAMS);
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAM_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::TEAMS);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);
}

TEST_CASE("the Team editor opens from no page but Add a team and Your teams", "[menu]") {
    const MenuPage page = GENERATE(MenuPage::GAME, MenuPage::MATCH_SETUP, MenuPage::TEAM_EDITOR, MenuPage::WELCOME);
    CAPTURE(page);
    Menu menu(page);
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == page);
}

TEST_CASE("the scheme's rules open from Match setup or its weapons, and back goes to Match setup", "[menu]") {
    const MenuPage from = GENERATE(MenuPage::MATCH_SETUP, MenuPage::SCHEME_WEAPONS);
    CAPTURE(from);
    Menu menu(from);
    CHECK(menu.apply(OpenSchemeRules{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SCHEME_RULES);
    CHECK(tab_of(MenuPage::SCHEME_RULES) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::SCHEME_RULES) == 0);
    // Its groups are its own, on the sections' keys and buttons.
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SCHEME_RULES);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);

    const MenuPage other = GENERATE(MenuPage::GAME, MenuPage::ADD_TEAM, MenuPage::SCHEME_RULES, MenuPage::WELCOME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenSchemeRules{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);
}

TEST_CASE("the Map editor opens from Match setup or the lobby, under the Game tab, and back goes there", "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    CHECK(menu.apply(OpenMapEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_EDITOR);
    CHECK(tab_of(MenuPage::MAP_EDITOR) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::MAP_EDITOR) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);

    const MenuPage other =
        GENERATE(MenuPage::GAME, MenuPage::ADD_TEAM, MenuPage::MAP_EDITOR, MenuPage::MAP_LIBRARY, MenuPage::WELCOME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenMapEditor{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);
}

TEST_CASE("the Map library opens from Match setup or the lobby, under the Game tab, and back goes there", "[menu]") {
    Menu menu(MenuPage::MATCH_SETUP);
    CHECK(menu.apply(OpenMapLibrary{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_LIBRARY);
    CHECK(tab_of(MenuPage::MAP_LIBRARY) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::MAP_LIBRARY) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_LIBRARY);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);

    const MenuPage other =
        GENERATE(MenuPage::GAME, MenuPage::MAP_EDITOR, MenuPage::MAP_LIBRARY, MenuPage::ADD_TEAM, MenuPage::HOST_GAME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenMapLibrary{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);
}

TEST_CASE(
    "the Map library opens over the lobby too, back goes to the lobby, and the Game tab holds the lobby meanwhile",
    "[menu]") {
    Menu menu(MenuPage::HOST_GAME);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.apply(OpenMapLibrary{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_LIBRARY);
    CHECK(menu.holds_lobby());

    // Another tab keeps it for the Game tab.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::SETTINGS}) == MenuRequest::NONE);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_LIBRARY);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.holds_lobby());

    // Opened from Match setup, it holds no lobby, and goes back there.
    Menu setup(MenuPage::MATCH_SETUP);
    CHECK(setup.apply(OpenMapLibrary{}) == MenuRequest::NONE);
    CHECK_FALSE(setup.holds_lobby());
    CHECK(setup.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(setup.page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("the Map editor opens over the lobby too, back goes to the lobby, and the Game tab holds the lobby meanwhile",
          "[menu]") {
    Menu menu(MenuPage::HOST_GAME);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.apply(OpenMapEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_EDITOR);
    CHECK(menu.holds_lobby());

    // Another tab keeps it for the Game tab.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::REPLAYS}) == MenuRequest::NONE);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MAP_EDITOR);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);

    // Opened from Match setup, it holds no lobby, and goes back there.
    Menu setup(MenuPage::MATCH_SETUP);
    CHECK(setup.apply(OpenMapEditor{}) == MenuRequest::NONE);
    CHECK_FALSE(setup.holds_lobby());
    CHECK(setup.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(setup.page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("the scheme's weapons open from Match setup or its rules, and back goes to Match setup", "[menu]") {
    const MenuPage from = GENERATE(MenuPage::MATCH_SETUP, MenuPage::SCHEME_RULES);
    CAPTURE(from);
    Menu menu(from);
    CHECK(menu.apply(OpenSchemeWeapons{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(tab_of(MenuPage::SCHEME_WEAPONS) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::SCHEME_WEAPONS) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::MATCH_SETUP);

    const MenuPage other = GENERATE(MenuPage::GAME, MenuPage::ADD_TEAM, MenuPage::SCHEME_WEAPONS, MenuPage::WELCOME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenSchemeWeapons{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);
}

TEST_CASE("the scheme's rules and weapons open over the lobby too, switch between each other and go back to the lobby",
          "[menu]") {
    const bool start_with_weapons = GENERATE(false, true);
    CAPTURE(start_with_weapons);
    Menu menu(MenuPage::HOST_GAME);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    if (start_with_weapons) {
        CHECK(menu.apply(OpenSchemeWeapons{}) == MenuRequest::NONE);
        CHECK(menu.page() == MenuPage::SCHEME_WEAPONS);
        CHECK(menu.holds_lobby());
        CHECK(menu.apply(OpenSchemeRules{}) == MenuRequest::NONE);
        CHECK(menu.page() == MenuPage::SCHEME_RULES);
        CHECK(menu.holds_lobby());
    } else {
        CHECK(menu.apply(OpenSchemeRules{}) == MenuRequest::NONE);
        CHECK(menu.page() == MenuPage::SCHEME_RULES);
        CHECK(menu.holds_lobby());
        CHECK(menu.apply(OpenSchemeWeapons{}) == MenuRequest::NONE);
        CHECK(menu.page() == MenuPage::SCHEME_WEAPONS);
        CHECK(menu.holds_lobby());
    }

    // Another tab keeps the lobby for the Game tab.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::SETTINGS}) == MenuRequest::NONE);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.holds_lobby());

    // Opened from Match setup, they hold no lobby and go back there.
    Menu setup(MenuPage::MATCH_SETUP);
    CHECK(setup.apply(OpenSchemeRules{}) == MenuRequest::NONE);
    CHECK_FALSE(setup.holds_lobby());
    CHECK(setup.apply(OpenSchemeWeapons{}) == MenuRequest::NONE);
    CHECK_FALSE(setup.holds_lobby());
    CHECK(setup.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(setup.page() == MenuPage::MATCH_SETUP);
}

TEST_CASE("Add a team does nothing from a page other than Match setup and the lobby", "[menu]") {
    const MenuPage page =
        GENERATE(MenuPage::GAME, MenuPage::REPLAYS, MenuPage::ADD_TEAM, MenuPage::HOST_GAME, MenuPage::WELCOME);
    CAPTURE(page);
    Menu menu(page);
    CHECK(menu.apply(OpenAddTeam{}) == MenuRequest::NONE);
    CHECK(menu.page() == page);
}

TEST_CASE("Join a game opens from the Game page only, under the Game tab, and back goes to the Game page", "[menu]") {
    Menu menu;
    CHECK(menu.apply(OpenJoinGame{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);
    CHECK(tab_of(MenuPage::JOIN_GAME) == MenuTab::GAME);
    CHECK(std::ranges::count(sections_of(MenuTab::GAME), MenuPage::JOIN_GAME) == 0);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);
    // Another tab keeps it for the Game tab's way back.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::REPLAYS}) == MenuRequest::NONE);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::GAME);

    const MenuPage other = GENERATE(MenuPage::MATCH_SETUP, MenuPage::REPLAYS, MenuPage::JOIN_GAME, MenuPage::WELCOME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenJoinGame{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);
}

TEST_CASE("Host a game opens from the WormNET page and the lobby from it, and leaving either goes to the WormNET page",
          "[menu]") {
    Menu menu(MenuPage::JOIN_GAME);
    CHECK(menu.apply(OpenHostGame{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::HOST_GAME);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    for (const MenuPage page : {MenuPage::HOST_GAME, MenuPage::LOBBY}) {
        CAPTURE(page);
        CHECK(tab_of(page) == MenuTab::GAME);
        CHECK(std::ranges::count(sections_of(MenuTab::GAME), page) == 0);
    }

    // The sections' keys do nothing there, and another tab keeps the lobby
    // for the Game tab's way back.
    CHECK(menu.apply(PreviousSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::SETTINGS}) == MenuRequest::NONE);
    CHECK(menu.page_in(MenuTab::GAME) == MenuPage::LOBBY);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);

    CHECK(menu.apply(OpenHostGame{}) == MenuRequest::NONE);
    CHECK(menu.apply(NextSection{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::HOST_GAME);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);
}

TEST_CASE("open_hosted_lobby moves Host a game to the lobby on the active or saved Game tab", "[menu]") {
    Menu active(MenuPage::HOST_GAME);
    CHECK(active.open_hosted_lobby());
    CHECK(active.page() == MenuPage::LOBBY);
    CHECK(active.holds_lobby());
    CHECK(active.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(active.page() == MenuPage::JOIN_GAME);

    // Switched to another tab while opening, it moves the Game tab's saved page.
    Menu away(MenuPage::HOST_GAME);
    CHECK(away.apply(ChooseTab{.tab = MenuTab::REPLAYS}) == MenuRequest::NONE);
    REQUIRE(away.page() == MenuPage::REPLAYS);
    CHECK(away.open_hosted_lobby());
    CHECK(away.page() == MenuPage::REPLAYS);
    CHECK(away.page_in(MenuTab::GAME) == MenuPage::LOBBY);
    CHECK(away.holds_lobby());
    CHECK(away.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(away.page() == MenuPage::LOBBY);

    // Does nothing when the Game tab is not on Host a game.
    Menu on_join(MenuPage::JOIN_GAME);
    CHECK_FALSE(on_join.open_hosted_lobby());
    CHECK(on_join.page() == MenuPage::JOIN_GAME);
}

TEST_CASE("Add a team opens from the lobby too, back goes to the lobby, and the Game tab holds the lobby meanwhile",
          "[menu]") {
    Menu menu(MenuPage::HOST_GAME);
    CHECK_FALSE(menu.holds_lobby());
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(OpenAddTeam{}) == MenuRequest::LIST_SAVED_TEAMS);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
    CHECK(menu.holds_lobby());

    // It only picks: a team in the lobby stays as it was brought.
    CHECK(menu.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);

    // Another tab keeps it for the Game tab.
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::REPLAYS}) == MenuRequest::NONE);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(ChooseTab{.tab = MenuTab::GAME}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::ADD_TEAM);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.holds_lobby());
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK_FALSE(menu.holds_lobby());

    // Opened from Match setup again, it goes back there, and the editor opens.
    Menu setup(MenuPage::MATCH_SETUP);
    CHECK(setup.apply(OpenAddTeam{}) == MenuRequest::LIST_SAVED_TEAMS);
    CHECK_FALSE(setup.holds_lobby());
    CHECK(setup.apply(OpenTeamEditor{}) == MenuRequest::NONE);
    CHECK(setup.page() == MenuPage::TEAM_EDITOR);
}

TEST_CASE("the Game tab holds the lobby while it is on the lobby, or on a page opened there", "[menu]") {
    const MenuPage page = GENERATE(MenuPage::GAME, MenuPage::MATCH_SETUP, MenuPage::ADD_TEAM, MenuPage::SCHEME_RULES,
                                   MenuPage::SCHEME_WEAPONS, MenuPage::MAP_LIBRARY, MenuPage::JOIN_GAME,
                                   MenuPage::HOST_GAME, MenuPage::REPLAYS, MenuPage::WELCOME);
    CAPTURE(page);
    CHECK_FALSE(Menu(page).holds_lobby());
    CHECK(Menu(MenuPage::LOBBY).holds_lobby());
}

TEST_CASE("the lobby of a game joined opens from the WormNET page, and back goes there", "[menu]") {
    Menu menu(MenuPage::JOIN_GAME);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::LOBBY);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);

    // A game hosted after it also goes back to the WormNET page.
    CHECK(menu.apply(OpenHostGame{}) == MenuRequest::NONE);
    CHECK(menu.apply(OpenLobby{}) == MenuRequest::NONE);
    CHECK(menu.apply(GoBack{}) == MenuRequest::NONE);
    CHECK(menu.page() == MenuPage::JOIN_GAME);
}

TEST_CASE("Host a game opens from the WormNET page only, and the lobby from Host a game and the WormNET page only",
          "[menu]") {
    const MenuPage other = GENERATE(MenuPage::GAME, MenuPage::MATCH_SETUP, MenuPage::REPLAYS, MenuPage::HOST_GAME,
                                    MenuPage::LOBBY, MenuPage::WELCOME);
    CAPTURE(other);
    Menu elsewhere(other);
    CHECK(elsewhere.apply(OpenHostGame{}) == MenuRequest::NONE);
    CHECK(elsewhere.page() == other);

    if (other != MenuPage::HOST_GAME) {
        CHECK(elsewhere.apply(OpenLobby{}) == MenuRequest::NONE);
        CHECK(elsewhere.page() == other);
    }
}
