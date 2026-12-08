// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/menu/menu_action.hh>

#include <algorithm>
#include <array>

namespace wh::menu {

namespace {

struct NamedAction {
    std::string_view name;
    MenuAction action;
};

constexpr auto NAMED_ACTIONS = std::to_array<NamedAction>({
    {.name = "quit", .action = Quit{}},
    {.name = "tab:game", .action = ChooseTab{.tab = MenuTab::GAME}},
    {.name = "tab:replays", .action = ChooseTab{.tab = MenuTab::REPLAYS}},
    {.name = "tab:settings", .action = ChooseTab{.tab = MenuTab::SETTINGS}},
    {.name = "section:previous", .action = PreviousSection{}},
    {.name = "section:next", .action = NextSection{}},
    {.name = "section:general", .action = ChooseSection{.page = MenuPage::SETTINGS_GENERAL}},
    {.name = "section:display", .action = ChooseSection{.page = MenuPage::SETTINGS_DISPLAY}},
    {.name = "section:match", .action = ChooseSection{.page = MenuPage::SETTINGS_MATCH}},
    {.name = "section:sound", .action = ChooseSection{.page = MenuPage::SETTINGS_SOUND}},
    {.name = "section:controls", .action = ChooseSection{.page = MenuPage::SETTINGS_CONTROLS}},
    {.name = "settings:game-folder", .action = ChangeGameFolder{}},
    {.name = "settings:window:windowed", .action = SetWindow{.fullscreen = false}},
    {.name = "settings:window:fullscreen", .action = SetWindow{.fullscreen = true}},
    {.name = "welcome:use-folder", .action = UseFoundFolder{}},
    {.name = "game:play", .action = OpenMatchSetup{}},
    {.name = "game:teams", .action = OpenTeams{}},
    {.name = "game:join", .action = OpenJoinGame{}},
    {.name = "match:add-team", .action = OpenAddTeam{}},
    {.name = "editor:open", .action = OpenTeamEditor{}},
    {.name = "match:rules", .action = OpenSchemeRules{}},
    {.name = "match:map-editor", .action = OpenMapEditor{}},
    {.name = "match:map-library", .action = OpenMapLibrary{}},
    {.name = OPEN_SCHEME_WEAPONS, .action = OpenSchemeWeapons{}},
    {.name = OPEN_HOST_GAME, .action = OpenHostGame{}},
    {.name = OPEN_LOBBY, .action = OpenLobby{}},
});

}  // namespace

std::optional<MenuAction> action_named(std::string_view name) {
    const auto named = std::ranges::find(NAMED_ACTIONS, name, &NamedAction::name);
    if (named == NAMED_ACTIONS.end()) {
        return std::nullopt;
    }

    return named->action;
}

}  // namespace wh::menu
