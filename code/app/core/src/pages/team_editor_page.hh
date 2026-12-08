// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_icons.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The data model the Team editor (pages/team-editor.rml) reads.
inline constexpr std::string_view TEAM_EDITOR_MODEL = "editor";

// What the page shows of `edit`: `name_0`, the team's name as typed in, and
// `name_1` to `name_8`, its worms'; `weapon`, `grave` ("Gravestone 3", or the
// name of the team's own in User\Graves, "skull"), `voice` and `fanfare`,
// the names of its speech bank and fanfare, and `problem`, why it
// can't be saved, or empty; `is_new`, whether it is a new team, not in the
// team file yet; and `saved_name`, its name as the file holds it, which the
// window asking before a delete names.
[[nodiscard]] rmlui::PageValues team_editor_values(const game::TeamEdit& edit);

// The page's model with no team; `about`, the name of the lit control,
// which the controls set as they take the focus, so the footer tells about
// it; `back`, the page the footer's way back goes to; and `weapon_icon` and
// `grave_icon`, whether the pictures beside those steppers show; and
// `asking`, whether the window asking before a delete shows; `in_match`
// (show_editor_in_match). Made once,
// before the page shows.
[[nodiscard]] std::expected<void, std::string> add_team_editor_model(rmlui::UI& ui);

// The page shows `edit`. Without `names` the names stay as the fields hold
// them, since the fields are where they are typed in.
void show_team_editor(rmlui::UI& ui, const game::TeamEdit& edit, bool names);

// Whether the team is in the match (`in_match`), which can't be deleted.
void show_editor_in_match(rmlui::UI& ui, bool in_match);

// The window asking whether to delete the team shows, or goes.
void show_delete_asked(rmlui::UI& ui, bool asking);

// The footer's way back names `page`, the page that opened the editor.
void show_editor_way_back(rmlui::UI& ui, std::string_view page);

// What the pictures beside the special weapon's and the grave's steppers
// show of a team: they're read again only when it changes.
struct EditorPictures {
    assets::TeamWeapon weapon{};
    std::int8_t grave = 0;
    std::string grave_file;

    bool operator==(const EditorPictures&) const = default;
};

[[nodiscard]] EditorPictures editor_pictures(const assets::Team& team);

// The pictures of `team` beside its steppers (game/team_icons.hh): its
// special weapon's as the game's Team editor shows it from `folder`, and its
// grave's, one of `graves` or its own, as "picture:team-weapon" and
// "picture:team-grave". One that doesn't read shows nothing.
void show_editor_pictures(rmlui::UI& ui, const filesystem::GameFolder& folder, const game::BuiltInGraveIcons& graves,
                          const assets::Team& team);

// What one of the page's controls asks of the edit.
enum class EditorChange : std::uint8_t {
    NAME,
    WEAPON,
    GRAVE,
    VOICE,
    FANFARE,
    SAVE,
    // DELETE TEAM: the window asks first.
    ASK_DELETE,
    // The window's CANCEL: the team stays.
    KEEP,
    // The window's DELETE.
    DELETE,
};

struct EditorStep {
    EditorChange change = EditorChange::SAVE;
    // The name's index, the team's first, for NAME.
    std::size_t name = 0;
    // The text typed in, for NAME.
    std::string text;
    match_setup::StepWay way = match_setup::StepWay::UP;

    bool operator==(const EditorStep&) const = default;
};

// The change an action asks for: "editor:name-" and the name's index, 0 to
// 8, then ':' and the text typed in; "editor:weapon:", "editor:grave:",
// "editor:voice:" or "editor:fanfare:" and "up" or "down"; "editor:save";
// "editor:delete", "editor:delete-cancel" or "editor:delete-team". None for any other action.
[[nodiscard]] std::optional<EditorStep> editor_step(std::string_view action);

// The worms an action asks random names for (game/random_names.hh), by their
// names' index, 1 to 8: "editor:random-name-" and a worm's index, as a right
// click on its field asks; "editor:random-name", the foot's X, for the worm
// whose field `lit` is ("name-1" to "name-8"), as each "?" beside a name in
// WA.exe's editor fills one; and "editor:random-names", all eight at once, as
// WA.exe's button beside them does. None for any other action, or for X with no
// worm's field lit.
[[nodiscard]] std::optional<std::vector<std::size_t>> random_names_asked(std::string_view action, std::string_view lit);

// The edit as the step leaves it. Whether the step was a change to it;
// SAVE and the delete's steps aren't.
bool change_team(game::TeamEdit& edit, const EditorStep& step);

}  // namespace wh::app
