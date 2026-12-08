// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_editor_page.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstddef>
#include <filesystem>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::app::change_team;
using wh::app::editor_step;
using wh::app::EditorChange;
using wh::app::EditorStep;
using wh::app::random_names_asked;
using wh::app::team_editor_values;
using wh::assets::Team;
using wh::game::TeamEdit;
using wh::match_setup::StepWay;
using wh::rmlui::PageValue;
using wh::rmlui::PageValues;

namespace {

Team saved_team() {
    Team team;
    team.name = wh::assets::make_team_name("1-UP");
    team.grave = 2;
    team.team_weapon = wh::assets::TeamWeapon::SUPER_SHEEP;
    for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
        team.worm_names.at(worm) = wh::assets::make_team_name(std::format("Worm {}", worm + 1));
    }

    return team;
}

PageValue text(std::string_view value) { return std::string(value); }

}  // namespace

TEST_CASE("the Team editor shows the team's names, its weapon, its grave, its voice and its fanfare", "[app]") {
    Team team = saved_team();
    team.speech_bank = wh::assets::make_team_path("Cyborg");
    // A name as the editor's list gives it, in the system's narrow encoding.
    team.fanfare = wh::assets::make_team_path(std::filesystem::path(u8"Fanfar\u00e9").string());
    const TeamEdit edit(team, 1);
    const PageValues values = team_editor_values(edit);
    CHECK(values.size() == 7 + wh::game::TEAM_NAME_COUNT);
    CHECK(values.at("voice") == text("Cyborg"));
    CHECK(values.at("fanfare") == text("Fanfar\xC3\xA9"));
    CHECK(values.at("name_0") == text("1-UP"));
    CHECK(values.at("name_1") == text("Worm 1"));
    CHECK(values.at("name_8") == text("Worm 8"));
    CHECK(values.at("weapon") == text("Super Sheep"));
    CHECK(values.at("grave") == text("Gravestone 3"));
    CHECK(values.at("problem") == text(""));
    CHECK(values.at("is_new") == PageValue{false});
    CHECK(values.at("saved_name") == text("1-UP"));

    Team own_grave = saved_team();
    own_grave.grave = -1;
    own_grave.custom_grave = wh::assets::CustomGrave{.file = wh::assets::make_team_path("Sk\xFCll"), .picture = {}};
    TeamEdit unnamed(own_grave, 0);
    unnamed.type_name(4, "");
    const PageValues shown = team_editor_values(unnamed);
    // The name of its own grave's file, in UTF-8, read as Windows-1252 where
    // the system's narrow encoding doesn't give these bytes.
    CHECK(shown.at("grave") == text("Sk\xC3\xBCll"));

    // A name as the editor's list gives it, in the system's narrow encoding.
    Team listed = own_grave;
    listed.custom_grave = wh::assets::CustomGrave{
        .file = wh::assets::make_team_path(std::filesystem::path(u8"Kreuz\u00e9").string()), .picture = {}};
    CHECK(team_editor_values(TeamEdit(listed, 0)).at("grave") == text("Kreuz\xC3\xA9"));
    CHECK(shown.at("name_4") == text(""));
    CHECK(shown.at("problem") == text("Worm 4 has no name"));
}

TEST_CASE("a new team in the Team editor isn't in the file yet, and names the team the file holds", "[app]") {
    const Team named = saved_team();
    const TeamEdit fresh = TeamEdit::new_team(Team(), 3);
    const PageValues values = team_editor_values(fresh);
    CHECK(fresh.is_new());
    CHECK(fresh.place() == 3);
    CHECK(values.at("is_new") == PageValue{true});
    CHECK(values.at("saved_name") == text(""));
    // Its names are empty, so it can't be saved until they are typed.
    CHECK(values.at("problem") == text("The team has no name"));

    // The window asking before a delete names the team as saved, not as typed.
    TeamEdit edit(named, 0);
    edit.type_name(0, "Robots");
    CHECK(team_editor_values(edit).at("saved_name") == text("1-UP"));
    CHECK_FALSE(edit.is_new());
}

TEST_CASE("the Team editor's actions name the change they ask for", "[app]") {
    CHECK(editor_step("editor:save") == EditorStep{});
    CHECK(editor_step("editor:name-0:2-UP") ==
          EditorStep{.change = EditorChange::NAME, .name = 0, .text = "2-UP", .way = StepWay::UP});
    // The text may be empty, or hold the separator itself.
    CHECK(editor_step("editor:name-8:") ==
          EditorStep{.change = EditorChange::NAME, .name = 8, .text = "", .way = StepWay::UP});
    CHECK(editor_step("editor:name-3:a:b") ==
          EditorStep{.change = EditorChange::NAME, .name = 3, .text = "a:b", .way = StepWay::UP});
    CHECK(editor_step("editor:weapon:down") ==
          EditorStep{.change = EditorChange::WEAPON, .name = 0, .text = "", .way = StepWay::DOWN});
    CHECK(editor_step("editor:grave:down") ==
          EditorStep{.change = EditorChange::GRAVE, .name = 0, .text = "", .way = StepWay::DOWN});
    CHECK(editor_step("editor:voice:up") ==
          EditorStep{.change = EditorChange::VOICE, .name = 0, .text = "", .way = StepWay::UP});
    CHECK(editor_step("editor:fanfare:down") ==
          EditorStep{.change = EditorChange::FANFARE, .name = 0, .text = "", .way = StepWay::DOWN});
    // DELETE TEAM, and its window's CANCEL and DELETE.
    CHECK(editor_step("editor:delete") ==
          EditorStep{.change = EditorChange::ASK_DELETE, .name = 0, .text = "", .way = StepWay::UP});
    CHECK(editor_step("editor:delete-cancel") ==
          EditorStep{.change = EditorChange::KEEP, .name = 0, .text = "", .way = StepWay::UP});
    CHECK(editor_step("editor:delete-team") ==
          EditorStep{.change = EditorChange::DELETE, .name = 0, .text = "", .way = StepWay::UP});

    const std::string_view other =
        GENERATE(as<std::string_view>{}, "editor:open", "editor:", "editor:save:", "saved:1", "editor:name-9:x",
                 "editor:name-/:x", "editor:name-12:x", "editor:name-1", "editor:name-1x", "editor:player:up",
                 "editor:weapon:left", "editor:grave", "editor:voice", "editor:fanfare:left", "editor:delete-",
                 "editor:deleted", "match:add-team");
    CAPTURE(other);
    CHECK_FALSE(editor_step(other).has_value());
}

TEST_CASE("the Team editor's random names are asked for one worm, the lit one, or all eight", "[app]") {
    using Worms = std::vector<std::size_t>;
    // A right click names its field; the lit field doesn't matter then.
    CHECK(random_names_asked("editor:random-name-1", "") == Worms{1});
    CHECK(random_names_asked("editor:random-name-8", "name-2") == Worms{8});
    // X asks for the worm whose field is lit.
    CHECK(random_names_asked("editor:random-name", "name-3") == Worms{3});
    CHECK(random_names_asked("editor:random-names", "save-team") == Worms{1, 2, 3, 4, 5, 6, 7, 8});

    // The team's own name has none, and X with no worm's field lit asks for none.
    const std::string_view lit =
        GENERATE(as<std::string_view>{}, "", "name-0", "name-9", "name-12", "name-", "weapon", "names-1");
    CAPTURE(lit);
    CHECK_FALSE(random_names_asked("editor:random-name", lit).has_value());

    const std::string_view other =
        GENERATE(as<std::string_view>{}, "editor:random-name-0", "editor:random-name-9", "editor:random-name-12",
                 "editor:random-name-", "editor:random-name1", "editor:random-names-1", "editor:random",
                 "editor:name-1:x", "editor:save", "random-names", "match:random-names");
    CAPTURE(other);
    CHECK_FALSE(random_names_asked(other, "name-1").has_value());
}

TEST_CASE("each of the Team editor's steps changes the team, and saving or deleting changes nothing", "[app]") {
    TeamEdit edit(saved_team(), 0);
    CHECK(change_team(edit, editor_step("editor:name-0:Robots").value()));
    CHECK(wh::assets::team_text(edit.team().name) == "Robots");
    CHECK(change_team(edit, editor_step("editor:weapon:up").value()));
    CHECK(edit.team().team_weapon != wh::assets::TeamWeapon::SUPER_SHEEP);
    CHECK(change_team(edit, editor_step("editor:grave:down").value()));
    CHECK(edit.team().grave == 1);
    edit.list_sounds({{.name = "English", .built_in = true}, {.name = "Mine", .built_in = false}},
                     {{.name = "Simple", .built_in = true}, {.name = "Tune", .built_in = false}});
    CHECK(change_team(edit, editor_step("editor:voice:up").value()));
    CHECK(wh::assets::team_text(edit.team().speech_bank) == "Mine");
    CHECK(change_team(edit, editor_step("editor:fanfare:down").value()));
    CHECK(wh::assets::team_text(edit.team().fanfare) == "Tune");

    const TeamEdit before = edit;
    const EditorChange asked =
        GENERATE(EditorChange::SAVE, EditorChange::ASK_DELETE, EditorChange::KEEP, EditorChange::DELETE);
    CHECK_FALSE(change_team(edit, EditorStep{.change = asked, .name = 0, .text = {}, .way = StepWay::UP}));
    CHECK(edit == before);
}

TEST_CASE("the Team editor's pictures change with the team's weapon and grave, and nothing else", "[app]") {
    const Team team = saved_team();
    Team renamed = team;
    renamed.name = wh::assets::make_team_name("2-UP");
    CHECK(wh::app::editor_pictures(renamed) == wh::app::editor_pictures(team));

    Team armed = team;
    armed.team_weapon = wh::assets::TeamWeapon::MAD_COW;
    CHECK(wh::app::editor_pictures(armed) != wh::app::editor_pictures(team));

    Team buried = team;
    buried.grave = 0;
    CHECK(wh::app::editor_pictures(buried) != wh::app::editor_pictures(team));

    // A team's own grave is pictured by its file's name.
    Team own = team;
    own.grave = -1;
    own.custom_grave = wh::assets::CustomGrave{.file = wh::assets::make_team_path("Skull"), .picture = {}};
    Team other = own;
    other.custom_grave->file = wh::assets::make_team_path("Bones");
    CHECK(wh::app::editor_pictures(own).grave_file == "Skull");
    CHECK(wh::app::editor_pictures(other) != wh::app::editor_pictures(own));

    // On one of the game's graves, an own grave the team keeps isn't shown.
    Team kept = own;
    kept.grave = 2;
    CHECK(wh::app::editor_pictures(kept) == wh::app::editor_pictures(team));
}
