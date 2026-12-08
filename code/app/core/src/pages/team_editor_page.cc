// SPDX-License-Identifier: GPL-3.0-or-later
#include <pages/team_editor_page.hh>

#include <pages/add_team_page.hh>

#include <wh/assets/game_files/team.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_icons.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/picture.hh>
#include <wh/utils/windows_1252.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace {

constexpr std::string_view EDITOR_ACTION = "editor:";
constexpr std::string_view NAME = "name-";
constexpr std::string_view SAVE = "save";
constexpr std::string_view RANDOM_NAME = "random-name";
constexpr std::string_view RANDOM_NAMES = "random-names";

struct ActionWord {
    EditorChange change;
    std::string_view word;
};

constexpr std::array<ActionWord, 4> WORDS{{
    {.change = EditorChange::SAVE, .word = SAVE},
    {.change = EditorChange::ASK_DELETE, .word = "delete"},
    {.change = EditorChange::KEEP, .word = "delete-cancel"},
    {.change = EditorChange::DELETE, .word = "delete-team"},
}};
constexpr std::string_view WEAPON_PICTURE = "team-weapon";
constexpr std::string_view GRAVE_PICTURE = "team-grave";

struct StepperName {
    EditorChange change;
    std::string_view name;
};

constexpr std::array<StepperName, 4> STEPPERS{{
    {.change = EditorChange::WEAPON, .name = "weapon:"},
    {.change = EditorChange::GRAVE, .name = "grave:"},
    {.change = EditorChange::VOICE, .name = "voice:"},
    {.change = EditorChange::FANFARE, .name = "fanfare:"},
}};

// A file or folder name the team record holds, in the system's narrow
// encoding as the editor's lists take it. A name that encoding doesn't give,
// from a team file of a Windows elsewhere, reads as Windows-1252.
std::string listed_text(const assets::TeamPath& file) {
    const auto end = std::ranges::find(file, std::uint8_t{0});
    const std::span<const std::uint8_t> name(file.begin(), end);
    std::string narrow;
    std::ranges::transform(name, std::back_inserter(narrow), [](std::uint8_t unit) { return static_cast<char>(unit); });
    if (auto listed = filesystem::utf8_file_name(narrow)) {
        return *std::move(listed);
    }

    return utils::utf8_from_windows_1252(name);
}

// The worm one digit names, 1 to 8, by its name's index: the team's own
// name, 0, is no worm's.
std::optional<std::size_t> worm_named(std::string_view digit) {
    if (digit.size() != 1 || digit.front() < '1') {
        return std::nullopt;
    }

    const auto index = static_cast<std::size_t>(digit.front() - '0');
    return index < game::TEAM_NAME_COUNT ? std::optional(index) : std::nullopt;
}

// One of the game's graves, or the name of the team's own in User\Graves.
std::string grave_text(const assets::Team& team) {
    if (team.grave >= 0) {
        return std::format("Gravestone {}", team.grave + 1);
    }

    return listed_text(team.custom_grave ? team.custom_grave->file : assets::TeamPath{});
}

// `icon` as the picture `picture`, and the switch `shown` saying whether it
// shows.
void show_picture(rmlui::UI& ui, std::string_view picture, std::string_view shown,
                  std::optional<game::MenuIcon>&& icon) {
    bool set = false;
    if (icon) {
        game::MenuIcon shown_icon = *std::move(icon);
        const auto made = ui.set_picture(
            picture,
            rmlui::Picture{.width = shown_icon.width, .height = shown_icon.height, .rgba = std::move(shown_icon.rgba)});
        if (!made) {
            spdlog::error("the Team editor can't show {}: {}", picture, made.error());
        }

        set = made.has_value();
    }

    spdlog::debug("the Team editor {} {}", set ? "shows" : "has no", picture);
    if (const auto made = ui.set_value(TEAM_EDITOR_MODEL, shown, set); !made) {
        spdlog::error("the Team editor can't show {}: {}", shown, made.error());
    }
}

std::optional<match_setup::StepWay> way_named(std::string_view name) {
    if (name == "up") {
        return match_setup::StepWay::UP;
    }

    if (name == "down") {
        return match_setup::StepWay::DOWN;
    }

    return std::nullopt;
}

}  // namespace

rmlui::PageValues team_editor_values(const game::TeamEdit& edit) {
    rmlui::PageValues values{
        {"weapon", weapon_name(edit.team())},
        {"grave", grave_text(edit.team())},
        {"voice", listed_text(edit.team().speech_bank)},
        {"fanfare", listed_text(edit.team().fanfare)},
        {"problem", edit.problem()},
        {"is_new", edit.is_new()},
        {"saved_name", edit.saved_name()},
    };
    for (std::size_t index = 0; index < game::TEAM_NAME_COUNT; ++index) {
        values.emplace(std::format("name_{}", index), edit.name(index));
    }

    return values;
}

std::expected<void, std::string> add_team_editor_model(rmlui::UI& ui) {
    rmlui::PageValues values = team_editor_values(game::TeamEdit(assets::Team{}, 0));
    values.insert_or_assign("problem", std::string());
    values.emplace("about", std::string());
    values.emplace("back", std::string("Add a team"));
    values.emplace("weapon_icon", false);
    values.emplace("grave_icon", false);
    values.emplace("asking", false);
    values.emplace("in_match", false);
    return ui.add_model(TEAM_EDITOR_MODEL, values);
}

EditorPictures editor_pictures(const assets::Team& team) {
    return EditorPictures{
        .weapon = team.team_weapon,
        .grave = team.grave,
        .grave_file = team.grave < 0 && team.custom_grave ? assets::team_text(team.custom_grave->file) : std::string(),
    };
}

void show_editor_pictures(rmlui::UI& ui, const filesystem::GameFolder& folder, const game::BuiltInGraveIcons& graves,
                          const assets::Team& team) {
    const auto weapon = team.weapon();
    show_picture(ui, WEAPON_PICTURE, "weapon_icon", weapon ? game::special_weapon_icon(folder, *weapon) : std::nullopt);
    show_picture(ui, GRAVE_PICTURE, "grave_icon", game::grave_icon(graves, team));
}

void show_editor_in_match(rmlui::UI& ui, bool in_match) {
    if (const auto set = ui.set_value(TEAM_EDITOR_MODEL, "in_match", in_match); !set) {
        spdlog::error("the Team editor can't show whether its team is in the match: {}", set.error());
    }
}

void show_delete_asked(rmlui::UI& ui, bool asking) {
    if (const auto set = ui.set_value(TEAM_EDITOR_MODEL, "asking", asking); !set) {
        spdlog::error("the Team editor can't show its window: {}", set.error());
    }
}

void show_editor_way_back(rmlui::UI& ui, std::string_view page) {
    if (const auto set = ui.set_value(TEAM_EDITOR_MODEL, "back", std::string(page)); !set) {
        spdlog::error("the Team editor can't name its way back: {}", set.error());
    }
}

void show_team_editor(rmlui::UI& ui, const game::TeamEdit& edit, bool names) {
    for (const auto& [name, value] : team_editor_values(edit)) {
        if (!names && name.starts_with("name_")) {
            continue;
        }

        if (const auto set = ui.set_value(TEAM_EDITOR_MODEL, name, value); !set) {
            spdlog::error("the Team editor can't show {}: {}", name, set.error());
        }
    }
}

std::optional<EditorStep> editor_step(std::string_view action) {
    if (!action.starts_with(EDITOR_ACTION)) {
        return std::nullopt;
    }

    const std::string_view asked = action.substr(EDITOR_ACTION.size());
    if (const auto word = std::ranges::find(WORDS, asked, &ActionWord::word); word != WORDS.end()) {
        return EditorStep{.change = word->change, .name = 0, .text = {}, .way = match_setup::StepWay::UP};
    }

    // One digit, then the text, which may hold anything.
    if (asked.starts_with(NAME) && asked.size() > NAME.size() + 1 && asked[NAME.size() + 1] == ':') {
        const char digit = asked[NAME.size()];
        const auto index = static_cast<std::size_t>(digit - '0');
        if (digit < '0' || index >= game::TEAM_NAME_COUNT) {
            return std::nullopt;
        }

        return EditorStep{.change = EditorChange::NAME,
                          .name = index,
                          .text = std::string(asked.substr(NAME.size() + 2)),
                          .way = match_setup::StepWay::UP};
    }

    for (const StepperName& stepper : STEPPERS) {
        if (asked.starts_with(stepper.name)) {
            const auto way = way_named(asked.substr(stepper.name.size()));
            if (!way) {
                return std::nullopt;
            }

            return EditorStep{.change = stepper.change, .name = 0, .text = {}, .way = *way};
        }
    }

    return std::nullopt;
}

std::optional<std::vector<std::size_t>> random_names_asked(std::string_view action, std::string_view lit) {
    if (!action.starts_with(EDITOR_ACTION)) {
        return std::nullopt;
    }

    const std::string_view asked = action.substr(EDITOR_ACTION.size());
    if (asked == RANDOM_NAMES) {
        std::vector<std::size_t> worms(assets::TEAM_WORM_COUNT);
        std::ranges::generate(worms, [next = std::size_t{1}]() mutable { return next++; });
        return worms;
    }

    std::optional<std::size_t> worm;
    if (asked == RANDOM_NAME && lit.starts_with(NAME)) {
        worm = worm_named(lit.substr(NAME.size()));
    } else if (asked.starts_with(RANDOM_NAME) && asked.substr(RANDOM_NAME.size()).starts_with('-')) {
        worm = worm_named(asked.substr(RANDOM_NAME.size() + 1));
    }

    if (!worm) {
        return std::nullopt;
    }

    return std::vector{*worm};
}

bool change_team(game::TeamEdit& edit, const EditorStep& step) {
    switch (step.change) {
    case EditorChange::NAME:
        edit.type_name(step.name, step.text);
        return true;
    case EditorChange::WEAPON:
        edit.step_weapon(step.way);
        return true;
    case EditorChange::GRAVE:
        edit.step_grave(step.way);
        return true;
    case EditorChange::VOICE:
        edit.step_speech_bank(step.way);
        return true;
    case EditorChange::FANFARE:
        edit.step_fanfare(step.way);
        return true;
    case EditorChange::SAVE:
    case EditorChange::ASK_DELETE:
    case EditorChange::KEEP:
    case EditorChange::DELETE:
        break;
    }

    return false;
}

}  // namespace wh::app
