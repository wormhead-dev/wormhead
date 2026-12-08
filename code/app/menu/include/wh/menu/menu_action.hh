// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/menu/menu_page.hh>

#include <optional>
#include <string_view>
#include <variant>

namespace wh::menu {

// A tab of the tab bar, chosen from any page: the page it was left on, or
// its first. Chosen on one of its own pages, it stays there.
struct ChooseTab {
    MenuTab tab = MenuTab::GAME;

    friend bool operator==(const ChooseTab&, const ChooseTab&) = default;
};

// The tab left of the shown one, or the last from the first, on the page
// it was left on.
struct PreviousTab {
    friend bool operator==(const PreviousTab&, const PreviousTab&) = default;
};

// The tab right of the shown one, or the first from the last, on the page
// it was left on.
struct NextTab {
    friend bool operator==(const NextTab&, const NextTab&) = default;
};

// The section left of the shown page under its tab, or the last from the
// first. A tab with one page stays on it.
struct PreviousSection {
    friend bool operator==(const PreviousSection&, const PreviousSection&) = default;
};

// The section right of the shown page under its tab, or the first from the
// last.
struct NextSection {
    friend bool operator==(const NextSection&, const NextSection&) = default;
};

// A section of its tab, chosen from any page, as its name in the title line
// is clicked.
struct ChooseSection {
    MenuPage page = MenuPage::GAME;

    friend bool operator==(const ChooseSection&, const ChooseSection&) = default;
};

// Back the way the page was opened: to Match setup from the pages behind
// it, to Add a team or Your teams from the Team editor, to the WormNET page
// from Host a game and to Host a game from the lobby, else to the Game
// page. On another tab's page it goes to the Game tab as it was left. On
// the Game page it does nothing.
struct GoBack {
    friend bool operator==(const GoBack&, const GoBack&) = default;
};

// The app closes.
struct Quit {
    friend bool operator==(const Quit&, const Quit&) = default;
};

// The system's folder dialog opens, to choose WA's folder.
struct ChangeGameFolder {
    friend bool operator==(const ChangeGameFolder&, const ChangeGameFolder&) = default;
};

// The window goes fullscreen, or back to a window.
struct SetWindow {
    bool fullscreen = false;

    friend bool operator==(const SetWindow&, const SetWindow&) = default;
};

// The Welcome page's folder becomes WA's folder. On another page it does
// nothing.
struct UseFoundFolder {
    friend bool operator==(const UseFoundFolder&, const UseFoundFolder&) = default;
};

// The Game page's PLAY: Match setup for a match on this PC. On another page
// it does nothing.
struct OpenMatchSetup {
    friend bool operator==(const OpenMatchSetup&, const OpenMatchSetup&) = default;
};

// Match setup's Add a team, or the lobby's Add your team: the saved teams to
// choose from. On another page it does nothing.
struct OpenAddTeam {
    friend bool operator==(const OpenAddTeam&, const OpenAddTeam&) = default;
};

// The Game page's Edit teams: the saved teams, to edit. On another page it
// does nothing.
struct OpenTeams {
    friend bool operator==(const OpenTeams&, const OpenTeams&) = default;
};

// Edit team on Add a team or Your teams: the Team editor, on the lit team. On
// another page it does nothing.
struct OpenTeamEditor {
    friend bool operator==(const OpenTeamEditor&, const OpenTeamEditor&) = default;
};

// Match setup's All rules: the scheme's rules, group by group. From its
// weapons too, whose tab is beside the groups. On another page it does
// nothing.
struct OpenSchemeRules {
    friend bool operator==(const OpenSchemeRules&, const OpenSchemeRules&) = default;
};

// Match setup's Map editor: the match's map, to make another. On another
// page it does nothing.
struct OpenMapEditor {
    friend bool operator==(const OpenMapEditor&, const OpenMapEditor&) = default;
};

// The Map library, from Match setup or the lobby: the game's own maps, to
// choose one. On another page it does nothing.
struct OpenMapLibrary {
    friend bool operator==(const OpenMapLibrary&, const OpenMapLibrary&) = default;
};

// Match setup's Weapons: the scheme's weapons. From its rules too, the tab
// beside their groups. On another page it does nothing.
struct OpenSchemeWeapons {
    friend bool operator==(const OpenSchemeWeapons&, const OpenSchemeWeapons&) = default;
};

// OpenSchemeWeapons's name, which the WEAPONS tab on the scheme's rules page
// asks for.
inline constexpr std::string_view OPEN_SCHEME_WEAPONS = "match:weapons";

// The Game page's WormNET row: the games to join. On another page it does
// nothing.
struct OpenJoinGame {
    friend bool operator==(const OpenJoinGame&, const OpenJoinGame&) = default;
};

// A room's head on the WormNET page: Host a game, in that room. On another
// page it does nothing.
struct OpenHostGame {
    friend bool operator==(const OpenHostGame&, const OpenHostGame&) = default;
};

// OpenHostGame's name, which the app asks for once it knows the room.
inline constexpr std::string_view OPEN_HOST_GAME = "join:host";

// Host a game's HOST GAME, or the WormNET page's JOIN GAME: the lobby of the
// game hosted or joined. On another page it does nothing.
struct OpenLobby {
    friend bool operator==(const OpenLobby&, const OpenLobby&) = default;
};

// OpenLobby's name, which the app asks for once the game is hosted or joined.
inline constexpr std::string_view OPEN_LOBBY = "host:lobby";

using MenuAction = std::variant<ChooseTab, PreviousTab, NextTab, PreviousSection, NextSection, ChooseSection, GoBack,
                                Quit, ChangeGameFolder, SetWindow, UseFoundFolder, OpenMatchSetup, OpenTeams,
                                OpenAddTeam, OpenTeamEditor, OpenSchemeRules, OpenMapEditor, OpenMapLibrary,
                                OpenSchemeWeapons, OpenJoinGame, OpenHostGame, OpenLobby>;

// The action a page's `action` attribute names: "quit"; "tab:" and the tab's
// name, "game", "replays" or "settings"; "section:previous" or
// "section:next"; "section:" and a section's name, "general", "display",
// "match" or "sound"; "settings:game-folder"; "settings:window:" and
// "windowed" or "fullscreen"; "welcome:use-folder"; "game:play";
// "game:teams"; "game:join"; "match:add-team"; "match:rules";
// "match:weapons"; "match:map-editor"; "match:map-library"; "editor:open";
// "join:host"; or "host:lobby". None for any other name.
[[nodiscard]] std::optional<MenuAction> action_named(std::string_view name);

}  // namespace wh::menu
