// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/menu/menu.hh>

#include <algorithm>
#include <cstddef>
#include <iterator>
#include <span>
#include <variant>

namespace wh::menu {

namespace {

// The item `by` items along `items` from `item`, going round from one end
// to the other.
template <typename T>
T step(std::span<const T> items, T item, std::ptrdiff_t by) {
    const std::ptrdiff_t count = std::ssize(items);
    const std::ptrdiff_t at = std::ranges::find(items, item) - items.begin();
    return items[static_cast<std::size_t>((((at + by) % count) + count) % count)];
}

MenuTab step_tab(MenuTab tab, std::ptrdiff_t by) { return step<MenuTab>(MENU_TABS, tab, by); }

MenuPage step_section(MenuPage page, std::ptrdiff_t by) { return step(sections_of(tab_of(page)), page, by); }

}  // namespace

MenuRequest Menu::apply(const MenuAction& action) {
    // The Welcome page has no tabs, sections or way back.
    const bool moves = std::holds_alternative<ChooseTab>(action) || std::holds_alternative<PreviousTab>(action) ||
                       std::holds_alternative<NextTab>(action) || std::holds_alternative<PreviousSection>(action) ||
                       std::holds_alternative<NextSection>(action) || std::holds_alternative<ChooseSection>(action) ||
                       std::holds_alternative<GoBack>(action);
    if (page_ == MenuPage::WELCOME && moves) {
        return MenuRequest::NONE;
    }

    const bool section = std::holds_alternative<PreviousSection>(action) || std::holds_alternative<NextSection>(action);
    const bool behind_game = page_ == MenuPage::MATCH_SETUP || page_ == MenuPage::ADD_TEAM ||
                             page_ == MenuPage::TEAM_EDITOR || page_ == MenuPage::TEAMS ||
                             page_ == MenuPage::SCHEME_RULES || page_ == MenuPage::MAP_EDITOR ||
                             page_ == MenuPage::MAP_LIBRARY || page_ == MenuPage::SCHEME_WEAPONS ||
                             page_ == MenuPage::JOIN_GAME || page_ == MenuPage::HOST_GAME || page_ == MenuPage::LOBBY;
    if (behind_game && section) {
        return MenuRequest::NONE;
    }

    const MenuPage before = page_;
    const MenuRequest request = std::visit([this](const auto& asked) { return take(asked); }, action);
    if (tab_of(page_) != tab_of(before)) {
        left_on_.at(tab_index(tab_of(before))) = before;
    }

    return request;
}

MenuPage Menu::page_in(MenuTab tab) const { return tab_of(page_) == tab ? page_ : left_on_.at(tab_index(tab)); }

void Menu::forget(MenuTab tab) { left_on_.at(tab_index(tab)) = page_of(tab); }

bool Menu::open_hosted_lobby() {
    if (page_ == MenuPage::HOST_GAME) {
        lobby_from_ = page_;
        page_ = MenuPage::LOBBY;
        return true;
    }

    MenuPage& game_page = left_on_.at(tab_index(MenuTab::GAME));
    if (game_page == MenuPage::HOST_GAME) {
        lobby_from_ = MenuPage::HOST_GAME;
        game_page = MenuPage::LOBBY;
        return true;
    }

    return false;
}

bool Menu::holds_lobby() const {
    const MenuPage game = page_in(MenuTab::GAME);
    return game == MenuPage::LOBBY || (game == MenuPage::ADD_TEAM && add_from_ == MenuPage::LOBBY) ||
           ((game == MenuPage::MAP_LIBRARY || game == MenuPage::MAP_EDITOR) && map_from_ == MenuPage::LOBBY) ||
           ((game == MenuPage::SCHEME_RULES || game == MenuPage::SCHEME_WEAPONS) && scheme_from_ == MenuPage::LOBBY);
}

MenuRequest Menu::take(const ChooseTab& chosen) {
    page_ = page_in(chosen.tab);
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const PreviousTab& /*previous*/) {
    page_ = page_in(step_tab(tab_of(page_), -1));
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const NextTab& /*next*/) {
    page_ = page_in(step_tab(tab_of(page_), 1));
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const PreviousSection& /*previous*/) {
    page_ = step_section(page_, -1);
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const NextSection& /*next*/) {
    page_ = step_section(page_, 1);
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const ChooseSection& chosen) {
    page_ = chosen.page;
    return MenuRequest::NONE;
}

MenuRequest Menu::take(const GoBack& /*back*/) {
    switch (page_) {
    case MenuPage::ADD_TEAM:
        page_ = add_from_;
        break;
    case MenuPage::MAP_LIBRARY:
    case MenuPage::MAP_EDITOR:
        page_ = map_from_;
        break;
    case MenuPage::SCHEME_RULES:
    case MenuPage::SCHEME_WEAPONS:
        page_ = scheme_from_;
        break;
    case MenuPage::TEAM_EDITOR:
        page_ = editor_from_;
        break;
    case MenuPage::HOST_GAME:
        page_ = MenuPage::JOIN_GAME;
        break;
    case MenuPage::LOBBY:
        page_ = lobby_from_;
        break;
    default:
        // From another tab, its way back is the Game tab's own.
        page_ = tab_of(page_) == MenuTab::GAME ? MenuPage::GAME : page_in(MenuTab::GAME);
        break;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const Quit& /*quit*/) { return MenuRequest::QUIT; }

MenuRequest Menu::take(const ChangeGameFolder& /*change*/) { return MenuRequest::CHOOSE_GAME_FOLDER; }

MenuRequest Menu::take(const SetWindow& set) {
    return set.fullscreen ? MenuRequest::ENTER_FULLSCREEN : MenuRequest::LEAVE_FULLSCREEN;
}

MenuRequest Menu::take(const UseFoundFolder& /*use*/) {
    return page_ == MenuPage::WELCOME ? MenuRequest::USE_FOUND_FOLDER : MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenMatchSetup& /*open*/) {
    if (page_ == MenuPage::GAME) {
        page_ = MenuPage::MATCH_SETUP;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenTeams& /*open*/) {
    if (page_ != MenuPage::GAME) {
        return MenuRequest::NONE;
    }

    page_ = MenuPage::TEAMS;
    return MenuRequest::LIST_SAVED_TEAMS;
}

MenuRequest Menu::take(const OpenAddTeam& /*open*/) {
    if (page_ != MenuPage::MATCH_SETUP && page_ != MenuPage::LOBBY) {
        return MenuRequest::NONE;
    }

    add_from_ = page_;
    page_ = MenuPage::ADD_TEAM;
    return MenuRequest::LIST_SAVED_TEAMS;
}

MenuRequest Menu::take(const OpenTeamEditor& /*open*/) {
    // Over the lobby, Add a team only picks: a team in the lobby stays as it
    // was brought.
    if ((page_ == MenuPage::ADD_TEAM && add_from_ == MenuPage::MATCH_SETUP) || page_ == MenuPage::TEAMS) {
        editor_from_ = page_;
        page_ = MenuPage::TEAM_EDITOR;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenSchemeRules& /*open*/) {
    if (page_ == MenuPage::MATCH_SETUP || page_ == MenuPage::LOBBY) {
        scheme_from_ = page_;
        page_ = MenuPage::SCHEME_RULES;
    } else if (page_ == MenuPage::SCHEME_WEAPONS) {
        page_ = MenuPage::SCHEME_RULES;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenMapEditor& /*open*/) {
    if (page_ == MenuPage::MATCH_SETUP || page_ == MenuPage::LOBBY) {
        map_from_ = page_;
        page_ = MenuPage::MAP_EDITOR;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenMapLibrary& /*open*/) {
    if (page_ == MenuPage::MATCH_SETUP || page_ == MenuPage::LOBBY) {
        map_from_ = page_;
        page_ = MenuPage::MAP_LIBRARY;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenSchemeWeapons& /*open*/) {
    if (page_ == MenuPage::MATCH_SETUP || page_ == MenuPage::LOBBY) {
        scheme_from_ = page_;
        page_ = MenuPage::SCHEME_WEAPONS;
    } else if (page_ == MenuPage::SCHEME_RULES) {
        page_ = MenuPage::SCHEME_WEAPONS;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenJoinGame& /*open*/) {
    if (page_ == MenuPage::GAME) {
        page_ = MenuPage::JOIN_GAME;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenHostGame& /*open*/) {
    if (page_ == MenuPage::JOIN_GAME) {
        page_ = MenuPage::HOST_GAME;
    }

    return MenuRequest::NONE;
}

MenuRequest Menu::take(const OpenLobby& /*open*/) {
    if (page_ == MenuPage::HOST_GAME || page_ == MenuPage::JOIN_GAME) {
        lobby_from_ = page_;
        page_ = MenuPage::LOBBY;
    }

    return MenuRequest::NONE;
}

}  // namespace wh::menu
