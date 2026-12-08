// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace wh::menu {

// The menu's pages. The pages behind the tabs' pages join them as they come.
enum class MenuPage : std::uint8_t {
    GAME,                 // the Game tab: the kinds of game and Play
    REPLAYS,              // the Replays tab: the recordings
    SETTINGS_GENERAL,     // the Settings tab's sections: WA's folder and the name,
    SETTINGS_DISPLAY,     // the window,
    SETTINGS_MATCH,       // how a match is drawn,
    SETTINGS_SOUND,       // the volumes,
    SETTINGS_CONTROLS,    // and the keys and buttons a match is played with
    WELCOME,              // the first run's, before the tabs: WA's folder
    MATCH_SETUP,          // behind the Game page's PLAY: the map, the scheme and the teams
    ADD_TEAM,             // behind Match setup's Add a team or the lobby's Add your team: the saved teams
    TEAM_EDITOR,          // behind Add a team or Your teams: a saved team's names and player
    TEAMS,                // behind the Game page's Edit teams: the saved teams, to edit
    SCHEME_RULES,         // behind Match setup's All rules: the scheme's rules
    MAP_EDITOR,           // behind Match setup's or the lobby's Map editor: the map, made
    MAP_LIBRARY,          // behind Match setup's or the lobby's Map library: the game's own maps
    SCHEME_WEAPONS,       // behind Match setup's Weapons: the scheme's weapons
    JOIN_GAME,            // behind the Game page's WormNET row: the games to join
    HOST_GAME,            // behind a WormNET room's head: the game's name and password
    LOBBY,                // behind Host a game's HOST GAME: the game hosted and its players
};

// The tab bar's tabs.
enum class MenuTab : std::uint8_t {
    GAME,
    REPLAYS,
    SETTINGS,
};

// The tabs from left to right.
inline constexpr std::array MENU_TABS{MenuTab::GAME, MenuTab::REPLAYS, MenuTab::SETTINGS};

// `tab`'s place in MENU_TABS.
[[nodiscard]] std::size_t tab_index(MenuTab tab);
// The tab `page` is under; the Welcome page leads to the Game tab, and Match
// setup, Add a team, Your teams, the Team editor, Join a game, Host a game
// and the lobby are behind it.
[[nodiscard]] MenuTab tab_of(MenuPage page);
// The page `tab` opens.
[[nodiscard]] MenuPage page_of(MenuTab tab);
// `tab`'s pages, its sections, in the order the triggers go through them
// and the title line lists them. The first is the page the tab opens.
[[nodiscard]] std::span<const MenuPage> sections_of(MenuTab tab);

}  // namespace wh::menu
