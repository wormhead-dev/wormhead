// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <string_view>

using wh::menu::action_named;
using wh::menu::ChangeGameFolder;
using wh::menu::ChooseSection;
using wh::menu::ChooseTab;
using wh::menu::MenuAction;
using wh::menu::MenuPage;
using wh::menu::MenuTab;
using wh::menu::NextSection;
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
using wh::menu::PreviousSection;
using wh::menu::Quit;
using wh::menu::SetWindow;
using wh::menu::UseFoundFolder;

TEST_CASE("the pages' action names are the menu's actions", "[menu]") {
    CHECK(action_named("quit") == MenuAction{Quit{}});
    CHECK(action_named("tab:game") == MenuAction{ChooseTab{.tab = MenuTab::GAME}});
    CHECK(action_named("tab:replays") == MenuAction{ChooseTab{.tab = MenuTab::REPLAYS}});
    CHECK(action_named("tab:settings") == MenuAction{ChooseTab{.tab = MenuTab::SETTINGS}});
    CHECK(action_named("section:previous") == MenuAction{PreviousSection{}});
    CHECK(action_named("section:next") == MenuAction{NextSection{}});
    CHECK(action_named("section:general") == MenuAction{ChooseSection{.page = MenuPage::SETTINGS_GENERAL}});
    CHECK(action_named("section:display") == MenuAction{ChooseSection{.page = MenuPage::SETTINGS_DISPLAY}});
    CHECK(action_named("section:match") == MenuAction{ChooseSection{.page = MenuPage::SETTINGS_MATCH}});
    CHECK(action_named("section:sound") == MenuAction{ChooseSection{.page = MenuPage::SETTINGS_SOUND}});
    CHECK(action_named("section:controls") == MenuAction{ChooseSection{.page = MenuPage::SETTINGS_CONTROLS}});
    CHECK(action_named("settings:game-folder") == MenuAction{ChangeGameFolder{}});
    CHECK(action_named("settings:window:windowed") == MenuAction{SetWindow{.fullscreen = false}});
    CHECK(action_named("settings:window:fullscreen") == MenuAction{SetWindow{.fullscreen = true}});
    CHECK(action_named("welcome:use-folder") == MenuAction{UseFoundFolder{}});
    CHECK(action_named("game:play") == MenuAction{OpenMatchSetup{}});
    CHECK(action_named("game:teams") == MenuAction{OpenTeams{}});
    CHECK(action_named("game:join") == MenuAction{OpenJoinGame{}});
    CHECK(action_named("match:add-team") == MenuAction{OpenAddTeam{}});
    CHECK(action_named("editor:open") == MenuAction{OpenTeamEditor{}});
    CHECK(action_named("match:rules") == MenuAction{OpenSchemeRules{}});
    CHECK(action_named("match:map-editor") == MenuAction{OpenMapEditor{}});
    CHECK(action_named("match:map-library") == MenuAction{OpenMapLibrary{}});
    CHECK(action_named("match:weapons") == MenuAction{OpenSchemeWeapons{}});
    CHECK(action_named("join:host") == MenuAction{OpenHostGame{}});
    CHECK(action_named("host:lobby") == MenuAction{OpenLobby{}});
}

TEST_CASE("any other name is no action", "[menu]") {
    const std::string_view name =
        GENERATE("", "play", "Quit", "quit ", "tab:", "tab:Game", "tab:game ", "tabs:game", "tab:play", "game",
                 "settings:", "settings:window", "settings:window:", "settings:window:Maximized",
                 "settings:game-folder ", "game-folder", "section:", "section", "section:Next", "section:next ",
                 "sections:next", "section:Sound", "section:game_files", "section:settings", "section:game", "sound",
                 "display", "welcome:", "welcome:use", "use-folder", "welcome:use-folder ", "welcome:Use-folder",
                 "game:", "game:play ", "game:Play", "play", "game:team", "game:teams ", "teams", "game:joins", "join",
                 "match:", "match:add", "add-team", "join:host:0", "join:", "host:", "host:lobby ", "lobby");
    CHECK_FALSE(action_named(name).has_value());
}
