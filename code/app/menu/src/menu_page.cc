// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/menu/menu_page.hh>

#include <algorithm>
#include <array>
#include <cstddef>
#include <span>

namespace wh::menu {

namespace {

constexpr std::array GAME_SECTIONS{MenuPage::GAME};
constexpr std::array REPLAYS_SECTIONS{MenuPage::REPLAYS};
constexpr std::array SETTINGS_SECTIONS{MenuPage::SETTINGS_GENERAL, MenuPage::SETTINGS_DISPLAY, MenuPage::SETTINGS_MATCH,
                                       MenuPage::SETTINGS_SOUND, MenuPage::SETTINGS_CONTROLS};

}  // namespace

std::size_t tab_index(MenuTab tab) {
    return static_cast<std::size_t>(std::ranges::find(MENU_TABS, tab) - MENU_TABS.begin());
}

MenuTab tab_of(MenuPage page) {
    switch (page) {
    case MenuPage::GAME:
    case MenuPage::WELCOME:
    case MenuPage::MATCH_SETUP:
    case MenuPage::ADD_TEAM:
    case MenuPage::TEAM_EDITOR:
    case MenuPage::TEAMS:
    case MenuPage::SCHEME_RULES:
    case MenuPage::MAP_EDITOR:
    case MenuPage::MAP_LIBRARY:
    case MenuPage::SCHEME_WEAPONS:
    case MenuPage::JOIN_GAME:
    case MenuPage::HOST_GAME:
    case MenuPage::LOBBY:
        return MenuTab::GAME;
    case MenuPage::REPLAYS:
        return MenuTab::REPLAYS;
    case MenuPage::SETTINGS_GENERAL:
    case MenuPage::SETTINGS_DISPLAY:
    case MenuPage::SETTINGS_MATCH:
    case MenuPage::SETTINGS_SOUND:
    case MenuPage::SETTINGS_CONTROLS:
        return MenuTab::SETTINGS;
    }

    return MenuTab::GAME;
}

MenuPage page_of(MenuTab tab) {
    switch (tab) {
    case MenuTab::GAME:
        return MenuPage::GAME;
    case MenuTab::REPLAYS:
        return MenuPage::REPLAYS;
    case MenuTab::SETTINGS:
        return MenuPage::SETTINGS_GENERAL;
    }

    return MenuPage::GAME;
}

std::span<const MenuPage> sections_of(MenuTab tab) {
    switch (tab) {
    case MenuTab::GAME:
        return GAME_SECTIONS;
    case MenuTab::REPLAYS:
        return REPLAYS_SECTIONS;
    case MenuTab::SETTINGS:
        return SETTINGS_SECTIONS;
    }

    return GAME_SECTIONS;
}

}  // namespace wh::menu
