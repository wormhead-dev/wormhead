// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>

#include <algorithm>
#include <array>
#include <cstdint>

namespace wh::menu {

// What an action asks of the app, past the menu's own page.
enum class MenuRequest : std::uint8_t {
    NONE,
    QUIT,
    CHOOSE_GAME_FOLDER,
    ENTER_FULLSCREEN,
    LEAVE_FULLSCREEN,
    // The folder the Welcome page shows, as WA's folder.
    USE_FOUND_FOLDER,
    // The saved teams, for Add a team or Your teams as it opens.
    LIST_SAVED_TEAMS,
};

// The menu's state: the page shown, the Game page at first. On the Welcome
// page there are no tabs or sections, and nothing to go back to: until WA's
// folder is set, the app makes a new menu for the tabs. Match setup is no
// section of its tab: the triggers go through its panels instead, and back
// goes to the Game page. Add a team is behind it, and back goes to it; the
// scheme's rules, the Map editor and the Map library are behind it too, and
// back goes to it. Your teams is behind the Game page's Edit teams, and back
// goes there. The Team editor is behind Add a team and Your teams, and back
// goes to the one that opened it.
// Join a game is behind the Game page's WormNET row, and back goes there.
// Host a game is behind it, and the lobby behind Host a game or behind Join
// a game for a game joined: back from either lobby goes back to Join a game,
// while back from Host a game also goes to Join a game. Add a team, the
// team, the scheme's rules and weapons, the Map editor and the Map library
// are behind the lobby too, and back goes to the lobby; the Team editor
// opens from none of the lobby's pages.
// A tab left keeps the page it was on, which it opens again when chosen,
// as back does from another tab's page to the Game tab.
class Menu {
public:
    Menu() = default;

    explicit Menu(MenuPage page) : page_(page) {}

    [[nodiscard]] MenuPage page() const { return page_; }

    // The page `tab` shows: the page shown, under it, or the page it was
    // left on.
    [[nodiscard]] MenuPage page_in(MenuTab tab) const;

    // `tab`, left, opens its first page again.
    void forget(MenuTab tab);

    // Whether the Game tab is on the lobby, or on Add a team, the scheme's
    // rules or weapons, the Map library or the Map editor over it: the page
    // shown, or the one the tab was left on.
    [[nodiscard]] bool holds_lobby() const;

    // Moves to `page_`, or the Game tab's saved page, from Host a game to
    // the lobby once an opening game opens: returns whether Host a game was
    // waiting to open.
    bool open_hosted_lobby();

    // Moves to the page the action asks for, and says what it asks of the app.
    MenuRequest apply(const MenuAction& action);

private:
    MenuRequest take(const ChooseTab& chosen);
    MenuRequest take(const PreviousTab& previous);
    MenuRequest take(const NextTab& next);
    MenuRequest take(const PreviousSection& previous);
    MenuRequest take(const NextSection& next);
    MenuRequest take(const ChooseSection& chosen);
    MenuRequest take(const GoBack& back);
    MenuRequest take(const Quit& quit);
    MenuRequest take(const ChangeGameFolder& change);
    MenuRequest take(const SetWindow& set);
    MenuRequest take(const UseFoundFolder& use);
    MenuRequest take(const OpenMatchSetup& open);
    MenuRequest take(const OpenTeams& open);
    MenuRequest take(const OpenAddTeam& open);
    MenuRequest take(const OpenTeamEditor& open);
    MenuRequest take(const OpenSchemeRules& open);
    MenuRequest take(const OpenMapEditor& open);
    MenuRequest take(const OpenMapLibrary& open);
    MenuRequest take(const OpenSchemeWeapons& open);
    MenuRequest take(const OpenJoinGame& open);
    MenuRequest take(const OpenHostGame& open);
    MenuRequest take(const OpenLobby& open);

    MenuPage page_ = MenuPage::GAME;
    // The page each tab was left on, in MENU_TABS' order.
    std::array<MenuPage, MENU_TABS.size()> left_on_ = [] {
        std::array<MenuPage, MENU_TABS.size()> first{};
        std::ranges::transform(MENU_TABS, first.begin(), page_of);
        return first;
    }();
    // The pages the Team editor, Add a team, the scheme's rules and weapons,
    // the Map library and the Map editor go back to.
    MenuPage editor_from_ = MenuPage::ADD_TEAM;
    MenuPage add_from_ = MenuPage::MATCH_SETUP;
    MenuPage scheme_from_ = MenuPage::MATCH_SETUP;
    MenuPage map_from_ = MenuPage::MATCH_SETUP;
};

}  // namespace wh::menu
