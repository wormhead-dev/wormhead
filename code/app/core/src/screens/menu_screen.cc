// SPDX-License-Identifier: GPL-3.0-or-later
#include <screens/menu_screen.hh>

#include <pages/add_team_page.hh>
#include <pages/hints_page.hh>
#include <pages/host_game_page.hh>
#include <pages/lobby_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/map_files_page.hh>
#include <pages/map_library_page.hh>
#include <pages/match_map_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/scheme_window_page.hh>
#include <pages/sections_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/team_steps.hh>
#include <pages/welcome_page.hh>
#include <screens/menu_world.hh>
#include <screens/stage_place.hh>
#include <screens/stage_view.hh>

#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/import_picture.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/menu/menu_stage.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/random_names.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/renderer/raster/indexed_surface.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

namespace {

// The menu's pages show by this name, each in place of the one before.
constexpr const char* PAGE_NAME = "menu";

// Next to the executable (wh_app_files in code/app/core's CMakeLists.txt).
const char* page_file(menu::MenuPage page) {
    switch (page) {
    case menu::MenuPage::GAME:
        return "pages/game.rml";
    case menu::MenuPage::REPLAYS:
        return "pages/replays.rml";
    case menu::MenuPage::SETTINGS_GENERAL:
        return "pages/settings-general.rml";
    case menu::MenuPage::SETTINGS_DISPLAY:
        return "pages/settings-display.rml";
    case menu::MenuPage::SETTINGS_MATCH:
        return "pages/settings-match.rml";
    case menu::MenuPage::SETTINGS_SOUND:
        return "pages/settings-sound.rml";
    case menu::MenuPage::SETTINGS_CONTROLS:
        return "pages/settings-controls.rml";
    case menu::MenuPage::WELCOME:
        return "pages/welcome.rml";
    case menu::MenuPage::MATCH_SETUP:
        return "pages/match-setup.rml";
    case menu::MenuPage::ADD_TEAM:
        return "pages/add-team.rml";
    case menu::MenuPage::TEAM_EDITOR:
        return "pages/team-editor.rml";
    case menu::MenuPage::TEAMS:
        return "pages/teams.rml";
    case menu::MenuPage::SCHEME_RULES:
        return "pages/scheme-rules.rml";
    case menu::MenuPage::MAP_EDITOR:
        return "pages/map-editor.rml";
    case menu::MenuPage::MAP_LIBRARY:
        return "pages/map-library.rml";
    case menu::MenuPage::SCHEME_WEAPONS:
        return "pages/scheme-weapons.rml";
    case menu::MenuPage::JOIN_GAME:
        return "pages/join-game.rml";
    case menu::MenuPage::HOST_GAME:
        return "pages/host-game.rml";
    case menu::MenuPage::LOBBY:
        return "pages/lobby.rml";
    }

    return "pages/game.rml";
}

// Escape goes back, Page Up and Page Down go through the tabs, and Q and E
// through the shown tab's sections.
std::optional<menu::MenuAction> menu_action(ui::Key key) {
    switch (key) {
    case ui::Key::ESCAPE:
        return menu::GoBack{};
    case ui::Key::PAGE_UP:
        return menu::PreviousTab{};
    case ui::Key::PAGE_DOWN:
        return menu::NextTab{};
    case ui::Key::Q:
        return menu::PreviousSection{};
    case ui::Key::E:
        return menu::NextSection{};
    default:
        return std::nullopt;
    }
}

ScreenRequest screen_request(menu::MenuRequest request) {
    switch (request) {
    case menu::MenuRequest::NONE:
        return ScreenRequest::NONE;
    case menu::MenuRequest::QUIT:
        return ScreenRequest::QUIT;
    case menu::MenuRequest::CHOOSE_GAME_FOLDER:
        return ScreenRequest::CHOOSE_GAME_FOLDER;
    case menu::MenuRequest::ENTER_FULLSCREEN:
        return ScreenRequest::ENTER_FULLSCREEN;
    case menu::MenuRequest::LEAVE_FULLSCREEN:
        return ScreenRequest::LEAVE_FULLSCREEN;
    case menu::MenuRequest::USE_FOUND_FOLDER:
        return ScreenRequest::USE_FOUND_FOLDER;
    case menu::MenuRequest::LIST_SAVED_TEAMS:
        return ScreenRequest::LIST_SAVED_TEAMS;
    }

    return ScreenRequest::NONE;
}

// Match setup's first control, and the Teams window's.
constexpr std::string_view SCHEME_ID = "scheme";
// Match setup's button to the scheme's rules.
constexpr std::string_view ALL_RULES_ID = "all-rules";
constexpr std::string_view WEAPONS_ID = "weapons";
constexpr std::string_view ADD_TEAM_ID = "add-team";
// The Team editor's DELETE TEAM, and its window's CANCEL.
constexpr std::string_view DELETE_TEAM_ID = "delete-team";
constexpr std::string_view TEAM_DELETE_CANCEL_ID = "team-delete-cancel";
constexpr std::string_view START_MATCH_ID = "start-match";
// Under it between an offline match's rounds.
constexpr std::string_view END_MATCH_ID = "end-match";
// What a team row's focus-shows names it as it takes the focus.
constexpr std::string_view TEAM_ROW_ABOUT = "team";
constexpr std::string_view EDIT_TEAMS_ID = "edit-teams";
// The Game page's WormNET.
constexpr std::string_view WORMNET_KIND_ID = "kind-wormnet";
// Its other kinds of game and PLAY, and the room it keeps for its stage.
constexpr std::string_view KIND_LOCAL_ID = "kind-local";
constexpr std::string_view KIND_STEAM_ID = "kind-steam";
constexpr std::string_view PLAY_ID = "play-face";
constexpr std::string_view STAGE_ID = "stage";
// The tab bar's tabs, and the Game tab, the lobby's.
constexpr std::string_view TAB_ID_START = "tab-";
constexpr std::string_view GAME_TAB_ID = "tab-game";
// Match setup's SAVE AS and DELETE, and its scheme window's name box and
// CANCEL to delete.
constexpr std::string_view SAVE_SCHEME_ID = "save-scheme";
constexpr std::string_view DELETE_SCHEME_ID = "delete-scheme";
constexpr std::string_view SCHEME_NAME_ID = "scheme-name";
constexpr std::string_view DELETE_CANCEL_ID = "delete-cancel";

// Whether `page` lists the saved teams, which the Team editor opens from.
bool lists_saved_teams(menu::MenuPage page) {
    return page == menu::MenuPage::ADD_TEAM || page == menu::MenuPage::TEAMS;
}

// What the stage's worm makes of the Game page's control `lit`.
game::StageMood stage_mood(std::string_view lit) {
    if (lit == KIND_LOCAL_ID) {
        return game::StageMood::LOCAL;
    }

    if (lit == WORMNET_KIND_ID) {
        return game::StageMood::WORMNET;
    }

    if (lit == KIND_STEAM_ID) {
        return game::StageMood::STEAM;
    }

    if (lit == EDIT_TEAMS_ID) {
        return game::StageMood::TEAMS;
    }

    return lit == PLAY_ID ? game::StageMood::PLAY : game::StageMood::NONE;
}

// On Match setup's page while the focus is in its Teams window, or its Map
// window.
constexpr std::string_view TEAMS_WINDOW_CLASS = "teams-window";
constexpr std::string_view MAP_WINDOW_CLASS = "map-window";
// The Map window's controls.
constexpr std::string_view NEW_MAP_ID = "new-map";
constexpr std::string_view MAP_LIBRARY_ID = "map-library";
constexpr std::string_view MAP_EDITOR_ID = "map-editor";
// The Map editor's saved maps: its two rows, and its window's controls.
constexpr std::string_view LOAD_MAP_ID = "load-map";
constexpr std::string_view SAVE_MAP_ID = "save-map";
constexpr std::string_view IMPORT_MAP_ID = "import-map";
constexpr std::string_view MAP_FIT_STRETCH_ID = "map-fit-stretch";
constexpr std::string_view MAP_NAME_ID = "map-name";
constexpr std::string_view MAP_DELETE_CANCEL_ID = "map-delete-cancel";
constexpr std::string_view FILES_CANCEL_ID = "files-cancel";
// The lobby's Map row, which opens the Map window for the host.
constexpr std::string_view LOBBY_MAP_ID = "match-map";

// Match setup's windows, left to right.
constexpr std::array SETUP_WINDOWS{SetupWindow::MAP, SetupWindow::SCHEME, SetupWindow::TEAMS};

// The page's classes for the window shown where they take turns, and the
// title line's window lit.
void show_window_classes(rmlui::UI& ui, SetupWindow window) {
    ui.set_page_class(TEAMS_WINDOW_CLASS, window == SetupWindow::TEAMS);
    ui.set_page_class(MAP_WINDOW_CLASS, window == SetupWindow::MAP);
    show_setup_windows(ui, window);
}

// The window that `control`, a control's id or what it tells about, is in.
SetupWindow window_of(std::string_view control) {
    if (control.starts_with(TEAM_ROW_ID) || control == TEAM_ROW_ABOUT || control == ADD_TEAM_ID ||
        control == START_MATCH_ID || control == END_MATCH_ID) {
        return SetupWindow::TEAMS;
    }

    if (control == NEW_MAP_ID || control == MAP_LIBRARY_ID || control == MAP_EDITOR_ID) {
        return SetupWindow::MAP;
    }

    return SetupWindow::SCHEME;
}

// Whether Match setup's `action` changes the match: its scheme, its teams
// or its map, or opens a page that does.
bool changes_match(std::string_view action) {
    if (scheme_step(action) || team_step(action) || scheme_window_action(action) || action == NEW_MAP_ACTION) {
        return true;
    }

    const auto named = menu::action_named(action);
    return named && (std::holds_alternative<menu::OpenAddTeam>(*named) ||
                     std::holds_alternative<menu::OpenSchemeRules>(*named) ||
                     std::holds_alternative<menu::OpenSchemeWeapons>(*named) ||
                     std::holds_alternative<menu::OpenMapEditor>(*named) ||
                     std::holds_alternative<menu::OpenMapLibrary>(*named));
}

// The Teams window's first control: its first team's row, or Add a team.
std::string first_team_control(const game::MatchTeams& teams) {
    return teams.teams().empty() ? std::string(ADD_TEAM_ID) : team_row_id(0);
}

// `window` shows where they take turns, its first control lit: whether it
// took the focus. Between an offline match's rounds (`between`) the Map
// window has no control, and the focus stays where it is.
bool light_window(rmlui::UI& ui, SetupWindow window, const game::MatchTeams& teams, bool between) {
    show_window_classes(ui, window);
    if (between && window == SetupWindow::MAP) {
        return true;
    }

    ui.refresh();
    std::string first(SCHEME_ID);
    if (window == SetupWindow::TEAMS) {
        first = first_team_control(teams);
    } else if (window == SetupWindow::MAP) {
        first = NEW_MAP_ID;
    }

    return MenuScreen::focus(ui, first);
}

// The step done to `teams`, with `open` the team whose controls show: the
// control the focus goes to after it, or none to stay.
std::optional<std::string> change_team(game::MatchTeams& teams, std::optional<std::size_t>& open,
                                       const TeamStep& step) {
    const std::size_t count = teams.teams().size();
    if (step.change == TeamChange::OPEN) {
        if (step.team >= count) {
            return std::nullopt;
        }

        // A press on the open team's row puts its controls away.
        if (open == step.team) {
            open.reset();
            return std::nullopt;
        }

        open = step.team;
        return std::string(OPEN_TEAM_ID);
    }

    if (!open || *open >= count) {
        return std::nullopt;
    }

    switch (step.change) {
    case TeamChange::COLOUR:
        teams.step_colour(*open, step.way);
        return std::nullopt;
    case TeamChange::WORMS:
        teams.step_worms(*open, step.way);
        return std::nullopt;
    case TeamChange::HANDICAP:
        teams.step_handicap(*open, step.way);
        return std::nullopt;
    case TeamChange::REMOVE:
    case TeamChange::OPEN:
        break;
    }

    // Taken out, its row goes to the team after it, or the one before.
    const std::size_t removed = *open;
    open.reset();
    teams.remove(removed);
    return teams.teams().empty() ? std::string(ADD_TEAM_ID) : team_row_id(std::min(removed, count - 2));
}

// The one of `all` after `at`, or before it, going round: the next window
// of Match setup, or value of the scheme's weapons.
template <typename Shown, std::size_t COUNT>
Shown step_round(const std::array<Shown, COUNT>& all, Shown at, bool next) {
    const auto index = static_cast<std::size_t>(std::ranges::find(all, at) - all.begin());
    return all.at(next ? (index + 1) % COUNT : (index + COUNT - 1) % COUNT);
}

std::optional<menu::MenuAction> menu_action(ui::UIAction action) {
    switch (action) {
    case ui::UIAction::BACK:
        return menu::GoBack{};
    case ui::UIAction::PREVIOUS_TAB:
        return menu::PreviousTab{};
    case ui::UIAction::NEXT_TAB:
        return menu::NextTab{};
    case ui::UIAction::PREVIOUS_SECTION:
        return menu::PreviousSection{};
    case ui::UIAction::NEXT_SECTION:
        return menu::NextSection{};
    default:
        return std::nullopt;
    }
}

// The sample a step of the Team editor asks for: one of the voice or the
// fanfare it stepped to, when the step lit another.
std::optional<game::TeamSample> sample_stepped(const assets::Team& before, const assets::Team& after,
                                               EditorChange change) {
    if (change == EditorChange::VOICE &&
        (before.speech_bank != after.speech_bank || before.speech_bank_built_in != after.speech_bank_built_in)) {
        return game::TeamSample::VOICE;
    }

    if (change == EditorChange::FANFARE &&
        (before.fanfare != after.fanfare || before.fanfare_built_in != after.fanfare_built_in)) {
        return game::TeamSample::FANFARE;
    }

    return std::nullopt;
}

}  // namespace

MenuScreen::MenuScreen(const std::filesystem::path& folder) : folder_(folder) {}

std::expected<MenuScreen, std::string> MenuScreen::create(rmlui::UI& ui, const MenuScreenOptions& options) {
    add_menu_hints(ui);
    MenuScreen screen(options.folder);
    screen.choices_ = options.choices;
    screen.rounds_ = options.rounds;
    screen.menu_.apply(menu::ChooseTab{.tab = options.tab});
    if (options.on_match_setup && options.tab == menu::MenuTab::GAME) {
        screen.menu_.apply(menu::OpenMatchSetup{});
    }

    if (const auto shown = screen.show(ui, screen.page()); !shown) {
        return std::unexpected(shown.error());
    }

    // Between rounds, the next round is a press away.
    if (screen.rounds_ && screen.page() == menu::MenuPage::MATCH_SETUP) {
        show_window_classes(ui, SetupWindow::TEAMS);
        ui.refresh();
        if (!focus(ui, START_MATCH_ID)) {
            spdlog::warn("Match setup's {} takes no focus", START_MATCH_ID);
        }
    }

    return screen;
}

std::expected<MenuScreen, std::string> MenuScreen::create_welcome(rmlui::UI& ui, const std::filesystem::path& folder) {
    add_menu_hints(ui);
    MenuScreen screen(folder);
    screen.menu_ = menu::Menu(menu::MenuPage::WELCOME);
    if (const auto shown = screen.show(ui, screen.page()); !shown) {
        return std::unexpected(shown.error());
    }

    return screen;
}

void MenuScreen::hide(rmlui::UI& ui) { ui.hide(PAGE_NAME); }

std::string MenuScreen::focused(const rmlui::UI& ui) { return ui.focused(PAGE_NAME); }

bool MenuScreen::focus(rmlui::UI& ui, std::string_view id) { return ui.focus(PAGE_NAME, id); }

void MenuScreen::advance(std::uint64_t now_ms) {
    if (!edit_) {
        sample_asked_.reset();
        sample_due_.reset();
    } else if (sample_asked_) {
        if (!sample_asked_->at) {
            sample_asked_->at = now_ms;
        }

        if (now_ms >= *sample_asked_->at + SAMPLE_DELAY_MS) {
            sample_due_ = sample_asked_->sample;
            sample_asked_.reset();
        }
    }

    if (world_) {
        world_->advance(now_ms);
    }

    if (stage_ && menu_.page() == menu::MenuPage::GAME) {
        stage_->stage().advance(now_ms);
    }
}

void MenuScreen::show_stage(std::optional<StageView>&& stage, rmlui::UI& ui) {
    stage_ = std::move(stage);
    stage_room_.reset();
    stage_shown_ = false;
    // The page lays itself out for a stage from its first frame, before its
    // room is known.
    ui.set_page_class(STAGE_CLASS, stage_.has_value());
}

bool MenuScreen::set_backend(const sdl::GpuDevice& device, game::DrawBackend backend) {
    const game::DrawBackend before = world_ ? world_->backend() : backend;
    if (world_ && !world_->set_backend(device, backend)) {
        return false;
    }

    if (stage_ && !stage_->set_backend(device, backend)) {
        // The sky and the stage are worlds of their own: one left on the
        // other backend, when its picture can't be made again either, still
        // draws.
        if (world_) {
            std::ignore = world_->set_backend(device, before);
        }

        return false;
    }

    return true;
}

void MenuScreen::follow_stage(rmlui::UI& ui) {
    if (!stage_) {
        // One that stopped drawing leaves the page.
        if (stage_shown_) {
            show_stage(std::nullopt, ui);
        }

        return;
    }

    if (menu_.page() != menu::MenuPage::GAME) {
        return;
    }

    stage_->stage().set_mood(stage_mood(focused(ui)));

    const auto room = ui.box(PAGE_NAME, STAGE_ID);
    if (room == stage_room_) {
        return;
    }

    stage_room_ = room;
    stage_shown_ = room && stage_fits(*room);
    // The rows keep to the left of a stage but for a room too small for it.
    // A page without the room, one not yet laid out at the window's size or
    // one too narrow, keeps the rows by its own style.
    ui.set_page_class(STAGE_CLASS, stage_shown_ || !room);
}

std::expected<void, std::string> MenuScreen::draw(const sdl::GpuDevice& device, const sdl::CommandBuffer& commands,
                                                  const sdl::SwapchainTexture& screen) {
    if (world_) {
        if (auto drawn = world_->draw(device, commands, screen); !drawn) {
            spdlog::warn("the menu's sky stops: {}", drawn.error());
            world_.reset();
        }
    }

    const bool staged = stage_ && stage_shown_ && stage_room_ && menu_.page() == menu::MenuPage::GAME;
    // The sky's pixels are of this screen's size, so the stage's are too.
    const auto place = staged ? stage_place(*stage_room_, most_stage_scale(static_cast<std::int32_t>(screen.width),
                                                                           static_cast<std::int32_t>(screen.height)))
                              : std::nullopt;
    if (place) {
        const renderer::ClipRect on_screen{.left = place->left,
                                           .top = place->top,
                                           .right = place->left + (game::MenuStage::WIDTH * place->scale),
                                           .bottom = place->top + (game::MenuStage::HEIGHT * place->scale)};
        if (auto drawn = stage_->draw(commands, screen, on_screen); !drawn) {
            spdlog::warn("the menu's stage stops: {}", drawn.error());
            stage_.reset();
        }
    }

    return {};
}

bool MenuScreen::apply_input(const ui::Event& event, rmlui::UI& ui) {
    // A dialog over the menu keeps them, and a text field with the focus
    // all but going back, as Escape and B type nothing.
    const auto* back_key = std::get_if<ui::KeyChanged>(&event);
    const auto* back_button = std::get_if<ui::ActionChanged>(&event);
    const bool back = (back_key != nullptr && back_key->key == ui::Key::ESCAPE) ||
                      (back_button != nullptr && back_button->action == ui::UIAction::BACK);
    if (ui.shows(rmlui::PageLayer::DIALOG) || (ui.text_field_focused() && !back)) {
        return false;
    }

    // Match setup's scheme window keeps the keys: back closes it, as CANCEL
    // does, and the others go to its controls.
    if (scheme_window_ && menu_.page() == menu::MenuPage::MATCH_SETUP) {
        if (!back) {
            return false;
        }

        const bool pressed = back_key != nullptr ? back_key->down && !back_key->repeat : back_button->down;
        if (pressed) {
            std::ignore =
                apply_scheme_window(SchemeWindowAction{.ask = SchemeWindowAsk::CANCEL, .typed = std::nullopt}, ui);
        }

        return true;
    }

    // The Team editor's window asking before a delete keeps them too: back
    // is its CANCEL.
    if (delete_asked_ && menu_.page() == menu::MenuPage::TEAM_EDITOR) {
        if (!back) {
            return false;
        }

        const bool pressed = back_key != nullptr ? back_key->down && !back_key->repeat : back_button->down;
        if (pressed) {
            ask_delete(false, ui);
        }

        return true;
    }

    // The Map editor's saved maps window keeps the keys as the scheme's
    // does: back is its CANCEL.
    if (map_files_.kind() && menu_.page() == menu::MenuPage::MAP_EDITOR) {
        if (!back) {
            return false;
        }

        const bool pressed = back_key != nullptr ? back_key->down && !back_key->repeat : back_button->down;
        if (pressed) {
            std::ignore =
                apply_map_files(MapFilesAction{.ask = MapFilesAsk::CANCEL, .row = 0, .typed = std::nullopt}, ui);
        }

        return true;
    }

    // While a hosted game opens, back is the opening window's CANCEL; the
    // tabs still switch.
    if (opening_window_ && back && menu_.page() == menu::MenuPage::HOST_GAME) {
        const bool pressed = back_key != nullptr ? back_key->down && !back_key->repeat : back_button->down;
        if (pressed) {
            opening_cancelled_ = true;
        }

        return true;
    }

    if (back && menu_.page() == menu::MenuPage::LOBBY && focused(ui) == SAY_ID) {
        const bool pressed = back_key != nullptr ? back_key->down && !back_key->repeat : back_button->down;
        if (pressed) {
            leave_say(ui);
        }

        return true;
    }

    if (const auto* key = std::get_if<ui::KeyChanged>(&event)) {
        const auto action = menu_action(key->key);
        if (!action) {
            return false;
        }

        // Held down, the key repeats; it goes through one tab a press.
        if (key->down && !key->repeat) {
            press(*action, ui);
        }

        return true;
    }

    if (const auto* changed = std::get_if<ui::ActionChanged>(&event)) {
        // The right stick chooses the weapons' value the tiles step;
        // elsewhere it does nothing.
        const bool next_value = changed->action == ui::UIAction::NEXT_VALUE;
        if (next_value || changed->action == ui::UIAction::PREVIOUS_VALUE) {
            if (menu_.page() != menu::MenuPage::SCHEME_WEAPONS) {
                return false;
            }

            if (changed->down) {
                show_weapon_value(step_round(match_setup::WEAPON_VALUES, weapon_value_, next_value), ui);
                sounds_.push_back(ui::Sound::CLICK);
            }

            return true;
        }

        const auto action = menu_action(changed->action);
        if (!action) {
            return false;
        }

        if (changed->down) {
            press(*action, ui);
        }

        return true;
    }

    return false;
}

ScreenRequest MenuScreen::apply_action(std::string_view action, rmlui::UI& ui) {
    // Whatever is pressed now takes the place of what waited.
    waiting_action_.clear();
    // Between an offline match's rounds, nothing of the match changes.
    // The page offers none of it; its controls sound refused.
    if (rounds_ && menu_.page() == menu::MenuPage::MATCH_SETUP && changes_match(action)) {
        sounds_.push_back(ui::Sound::REFUSED);
        return ScreenRequest::NONE;
    }

    if (const auto asked = scheme_window_action(action)) {
        return menu_.page() == menu::MenuPage::MATCH_SETUP ? apply_scheme_window(*asked, ui) : ScreenRequest::NONE;
    }

    // While the scheme's window shows, its controls alone are pressed.
    if (scheme_window_) {
        return ScreenRequest::NONE;
    }

    if (auto asked = map_files_action(action)) {
        if (menu_.page() != menu::MenuPage::MAP_EDITOR) {
            return ScreenRequest::NONE;
        }

        // X deletes the lit row's map.
        if (asked->ask == MapFilesAsk::DELETE) {
            const auto row = saved_map_row(focused(ui));
            if (!row) {
                return ScreenRequest::NONE;
            }

            asked->row = *row;
        }

        if (asked->ask == MapFilesAsk::SAVE_AS && map_edit_ && map_edit_->making()) {
            waiting_action_ = action;
            return ScreenRequest::NONE;
        }

        return apply_map_files(*asked, ui);
    }

    // While the saved maps' window shows, its controls alone are pressed.
    if (map_files_.kind()) {
        return ScreenRequest::NONE;
    }

    if (const auto step = scheme_step(action)) {
        if (!step->option) {
            scheme_way_ = step->way;
            return ScreenRequest::STEP_SCHEME;
        }

        // As WA's clicks on the lobby's icons, going round at the ends.
        choices_.scheme.step_quick_option(*step->option, step->way, match_setup::StepEnds::WRAP);
        show_match_setup(ui, choices_.scheme);
        return ScreenRequest::NONE;
    }

    if (const auto step = rule_step(action)) {
        // As the game options window's clicks, going round at the ends.
        game::MatchScheme& scheme = active_scheme();
        scheme.step_rule(step->rule, step->way, match_setup::StepEnds::WRAP);
        const bool over_lobby = menu_.holds_lobby();
        show_scheme_rules(ui, scheme, rules_section_, over_lobby, shows_wormhead_tab());
        return over_lobby ? ScreenRequest::CHANGE_LOBBY_SCHEME : ScreenRequest::NONE;
    }

    if (const auto step = wormhead_rule_step(action)) {
        if (menu_.page() != menu::MenuPage::SCHEME_RULES || !shows_wormhead_tab()) {
            return ScreenRequest::NONE;
        }

        game::MatchScheme& scheme = active_scheme();
        const assets::WormheadRules before = scheme.wormhead_rules();
        step_wormhead_rule(scheme, step->rule, step->way);
        const bool over_lobby = menu_.holds_lobby();
        show_scheme_rules(ui, scheme, rules_section_, over_lobby, shows_wormhead_tab());
        // A rule no match plays yet has its row only while the scheme holds
        // it: put back, the row goes, and the light moves to the first row.
        if (wormhead_rule_shown(before, step->rule) && !wormhead_rule_shown(scheme.wormhead_rules(), step->rule)) {
            ui.refresh();
            if (!focus(ui, first_rule_id(rules_section_))) {
                spdlog::warn("the scheme's rules' {} takes no focus", first_rule_id(rules_section_));
            }
        }

        return over_lobby && scheme.wormhead_rules() != before ? ScreenRequest::CHANGE_LOBBY_SCHEME
                                                               : ScreenRequest::NONE;
    }

    if (action == START_MATCH_ACTION) {
        if (menu_.page() != menu::MenuPage::MATCH_SETUP) {
            return ScreenRequest::NONE;
        }

        // Once the match is over, no round is next.
        if (rounds_ && rounds_->played.match_over) {
            sounds_.push_back(ui::Sound::REFUSED);
            return ScreenRequest::NONE;
        }

        return ScreenRequest::START_MATCH;
    }

    if (action == END_MATCH_ACTION) {
        if (menu_.page() == menu::MenuPage::MATCH_SETUP && rounds_) {
            end_rounds(ui);
        }

        return ScreenRequest::NONE;
    }

    if (const auto place = library_map_chosen(action)) {
        if (menu_.page() != menu::MenuPage::MAP_LIBRARY || *place >= library_maps_.size()) {
            return ScreenRequest::NONE;
        }

        library_pick_ = library_maps_[*place];
        return ScreenRequest::PICK_LIBRARY_MAP;
    }

    if (action == SAY_ACTION) {
        if (menu_.page() == menu::MenuPage::LOBBY) {
            jump_to_say(ui);
        }

        return ScreenRequest::NONE;
    }

    if (action == CANCEL_JOIN_ACTION) {
        if (menu_.page() == menu::MenuPage::LOBBY) {
            apply(menu::GoBack{}, ui);
        }

        return ScreenRequest::NONE;
    }

    if (action == STAY_ACTION || action == LEAVE_ACTION) {
        if (menu_.page() != menu::MenuPage::LOBBY || !leave_asked_) {
            return ScreenRequest::NONE;
        }

        if (action == STAY_ACTION) {
            show_leave_window(false, ui);
            return ScreenRequest::NONE;
        }

        // Leaving, the lobby goes with its window.
        leave_asked_ = false;
        before_leave_.clear();
        show_leave_question(ui, false);
        apply(menu::GoBack{}, ui);
        return ScreenRequest::NONE;
    }

    if (auto nick = player_asked_away(action)) {
        // Only a player the host may send away now.
        if (menu_.page() == menu::MenuPage::LOBBY && !remove_asked_ && std::ranges::contains(removable_, *nick)) {
            show_remove_window(*std::move(nick), ui);
        }

        return ScreenRequest::NONE;
    }

    if (action == KEEP_PLAYER_ACTION || action == REMOVE_PLAYER_ACTION) {
        if (menu_.page() != menu::MenuPage::LOBBY || !remove_asked_) {
            return ScreenRequest::NONE;
        }

        const bool remove = action == REMOVE_PLAYER_ACTION;
        if (remove) {
            removed_ = *remove_asked_;
        }

        show_remove_window(std::nullopt, ui);
        return remove ? ScreenRequest::REMOVE_PLAYER : ScreenRequest::NONE;
    }

    if (action == MAP_WINDOW_ACTION) {
        if (menu_.page() == menu::MenuPage::LOBBY && !map_window_) {
            switch_map_window(true, ui);
        }

        return ScreenRequest::NONE;
    }

    if (action == NEW_MAP_ACTION) {
        // Over the lobby, the window goes with the map made.
        if (menu_.page() == menu::MenuPage::LOBBY && map_window_) {
            switch_map_window(false, ui);
            return ScreenRequest::NEW_MAP;
        }

        return menu_.page() == menu::MenuPage::MATCH_SETUP ? ScreenRequest::NEW_MAP : ScreenRequest::NONE;
    }

    if (const auto step = map_step(action)) {
        if (!map_edit_) {
            return ScreenRequest::NONE;
        }

        // A colour map disables the shapes and the sliders, and one of a size
        // no match plays isn't used.
        if (refused_map_change(*map_edit_, *step)) {
            sounds_.push_back(ui::Sound::REFUSED);
            return ScreenRequest::NONE;
        }

        if (step->change == MapChange::USE) {
            if (map_edit_->making()) {
                waiting_action_ = action;
                return ScreenRequest::NONE;
            }

            // WA.exe's OK cuts a colour map of too many colours first.
            map_edit_->cut_colours();
            const bool over_lobby = menu_.holds_lobby();
            if (over_lobby) {
                used_map_ = map_edit_->map_file();
            } else {
                choices_.map = map_edit_->source();
            }

            apply(menu::GoBack{}, ui);
            return over_lobby ? ScreenRequest::USE_LOBBY_MAP : ScreenRequest::NONE;
        }

        if (step->change == MapChange::SHAPE || step->change == MapChange::ROLL) {
            rolled_shape_ = shape_rolled(*map_edit_, *step);
            return ScreenRequest::ROLL_MAP;
        }

        if (change_map(*map_edit_, *step)) {
            show_map_editor(ui, *map_edit_);
        }

        return ScreenRequest::NONE;
    }

    // A group's name on the title line, from the weapons' tab too.
    if (const auto section = rules_section_chosen(action)) {
        if (*section == WORMHEAD_SECTION && !shows_wormhead_tab()) {
            return ScreenRequest::NONE;
        }

        if (menu_.page() == menu::MenuPage::SCHEME_WEAPONS) {
            apply(menu::OpenSchemeRules{}, ui);
        }

        if (menu_.page() == menu::MenuPage::SCHEME_RULES) {
            show_rule_section(*section, ui);
        }

        return ScreenRequest::NONE;
    }

    if (menu_.page() == menu::MenuPage::SCHEME_WEAPONS) {
        if (const auto change = weapon_change(action, weapon_lit_)) {
            // As the weapon window's clicks. A tile that's off takes none,
            // and its press and X's hint say so as they sound.
            game::MatchScheme& scheme = active_scheme();
            if (change_weapons(scheme, *change, weapon_value_)) {
                const bool over_lobby = menu_.holds_lobby();
                show_scheme_weapons(ui, scheme, weapon_value_, weapon_lit_, over_lobby);
                return over_lobby ? ScreenRequest::CHANGE_LOBBY_SCHEME : ScreenRequest::NONE;
            }

            return ScreenRequest::NONE;
        }

        if (const auto value = weapon_value_chosen(action, weapon_value_)) {
            show_weapon_value(*value, ui);
            return ScreenRequest::NONE;
        }
    }

    if (const auto step = team_step(action)) {
        const std::optional<std::string> next = change_team(choices_.teams, open_team_, *step);
        show_match_teams(ui, choices_.teams, open_team_, nullptr);
        // The controls the step showed are there from the next update.
        ui.refresh();
        // Focusing the opened team's row first scrolls it into view on a
        // short window, where the rows scroll; then the focus goes to its
        // steppers.
        if (next && open_team_ && !focus(ui, team_row_id(*open_team_))) {
            spdlog::warn("Match setup's team {} has no row", *open_team_);
        }

        if (next && !focus(ui, *next)) {
            spdlog::warn("Match setup's {} takes no focus", *next);
        }

        return ScreenRequest::NONE;
    }

    if (const auto place = saved_team_chosen(action)) {
        add_saved_team(*place, ui);
        return ScreenRequest::NONE;
    }

    if (auto worms = random_names_asked(action, focused(ui))) {
        // While the window asks, its controls alone are pressed.
        if (!edit_ || delete_asked_) {
            return ScreenRequest::NONE;
        }

        names_asked_ = *std::move(worms);
        return ScreenRequest::RANDOM_NAMES;
    }

    if (const auto step = editor_step(action)) {
        if (!edit_) {
            return ScreenRequest::NONE;
        }

        if (step->change == EditorChange::ASK_DELETE || step->change == EditorChange::KEEP) {
            // A team in the match can't be deleted, as the game's lobby takes
            // its team out of the editor's list: the button's sound refuses.
            const bool refused = step->change == EditorChange::ASK_DELETE && editing_match_team();
            if (!refused && !edit_->is_new()) {
                ask_delete(step->change == EditorChange::ASK_DELETE, ui);
            }

            return ScreenRequest::NONE;
        }

        // While the window asks, its controls alone are pressed.
        if (delete_asked_ || step->change == EditorChange::DELETE) {
            return delete_asked_ && step->change == EditorChange::DELETE ? ScreenRequest::DELETE_TEAM
                                                                         : ScreenRequest::NONE;
        }

        if (step->change == EditorChange::SAVE) {
            return edit_->problem().empty() ? ScreenRequest::SAVE_TEAM : ScreenRequest::NONE;
        }

        const assets::Team before = edit_->team();
        if (change_team(*edit_, *step)) {
            if (const auto sample = sample_stepped(before, edit_->team(), step->change)) {
                sample_asked_ = SampleAsked{.sample = *sample, .at = std::nullopt};
            }

            show_team_editor(ui, *edit_, false);
        }

        return ScreenRequest::NONE;
    }

    // A window's name on the title line lights it, as Q and E do.
    if (const auto window = setup_window_chosen(action)) {
        if (menu_.page() == menu::MenuPage::MATCH_SETUP &&
            !light_window(ui, *window, choices_.teams, rounds_.has_value())) {
            spdlog::warn("Match setup's window takes no focus");
        }

        return ScreenRequest::NONE;
    }

    const auto named = menu::action_named(action);
    if (!named) {
        spdlog::debug("the menu has no action named {}", action);
        return ScreenRequest::NONE;
    }

    if (delete_asked_) {
        return ScreenRequest::NONE;
    }

    // Create a new team asks the app for the team the editor starts on.
    if (std::holds_alternative<menu::OpenTeamEditor>(*named) && focused(ui) == NEW_TEAM_ID) {
        return can_make_team() ? ScreenRequest::NEW_TEAM : ScreenRequest::NONE;
    }

    if (std::holds_alternative<menu::OpenTeamEditor>(*named) && !open_team_editor(ui)) {
        return ScreenRequest::NONE;
    }

    return screen_request(apply(*named, ui));
}

menu::MenuRequest MenuScreen::apply(const menu::MenuAction& action, rmlui::UI& ui) {
    menu::Menu next = menu_;
    const menu::MenuRequest request = next.apply(action);
    const bool from_setup = menu_.page() == menu::MenuPage::MATCH_SETUP;
    const bool from_lobby = menu_.page() == menu::MenuPage::LOBBY;
    // Between an offline match's rounds Match setup is left only by its own
    // buttons, as WA's offline screen is: another tab or page is refused.
    if (rounds_ && from_setup && next.page() != menu::MenuPage::MATCH_SETUP) {
        sounds_.push_back(ui::Sound::REFUSED);
        return menu::MenuRequest::NONE;
    }

    // From Match setup or the lobby the scheme's rules open on their first
    // group, its weapons on their ammo, and from Match setup the Map editor on
    // the match's map. Back on the Game tab, they are as they were left.
    if ((from_setup || from_lobby) && next.page() == menu::MenuPage::SCHEME_RULES) {
        rules_section_ = match_setup::RuleGroup::GAME;
    }

    if ((from_setup || from_lobby) && next.page() == menu::MenuPage::SCHEME_WEAPONS) {
        weapon_value_ = match_setup::WeaponValue::AMMO;
        weapon_lit_.clear();
    }

    if (from_setup && next.page() == menu::MenuPage::MAP_EDITOR) {
        map_edit_.emplace(choices_.map.value_or(game::seeded_map(0)));
    }

    // Over the lobby, the Map editor opens on the last map file the host
    // made, even under a map of the library, or as from Match setup with
    // none.
    if (from_lobby && next.page() == menu::MenuPage::MAP_EDITOR) {
        map_edit_.emplace(lobby_map_.own ? game::MatchMapSource(*lobby_map_.own) : game::seeded_map(0));
    }

    // Off the lobby, its Map window goes, and the Map row is the lobby's
    // lit control.
    if (map_window_ && next.page() != menu::MenuPage::LOBBY) {
        switch_map_window(false, ui);
    }

    if (remove_asked_ && next.page() != menu::MenuPage::LOBBY) {
        show_remove_window(std::nullopt, ui);
    }

    if (next.page() == menu::MenuPage::MAP_LIBRARY && menu_.page() != menu::MenuPage::MAP_LIBRARY &&
        (from_setup || from_lobby)) {
        library_maps_ = game::library_maps();
    }

    // Each tab left keeps its page's lit control: the one lit as it goes, or
    // the last one before the focus went up to the tab bar.
    if (menu::tab_of(menu_.page()) != menu::tab_of(next.page())) {
        follow_focus(ui);
    }

    if (next.page() != menu_.page()) {
        if (const auto shown = show(ui, next.page()); !shown) {
            spdlog::error("the menu stays on its page: {}", shown.error());
            next = menu_;
        }
    }

    const menu::MenuPage before = menu_.page();
    // A new team the editor didn't save has no row: back is on Create a new
    // team.
    std::string edited_row;
    if (edit_) {
        edited_row = edit_->is_new() ? std::string(NEW_TEAM_ID) : std::format("{}{}", SAVED_ROW_ID, edit_->place());
    }

    menu_ = next;
    // Off the Team editor its team is dropped, unsaved, and off the Map
    // editor its map, unused: another tab keeps them for its way back.
    if (menu_.page_in(menu::MenuTab::GAME) != menu::MenuPage::TEAM_EDITOR) {
        edit_.reset();
        delete_asked_ = false;
    }

    if (menu_.page_in(menu::MenuTab::GAME) != menu::MenuPage::MAP_EDITOR) {
        map_edit_.reset();
        map_files_.reset();
        waiting_action_.clear();
    }

    if (menu_.page_in(menu::MenuTab::GAME) != menu::MenuPage::HOST_GAME) {
        opening_window_ = false;
        opening_focus_ = false;
        opening_cancelled_ = false;
    }

    if (menu_.page_in(menu::MenuTab::GAME) != menu::MenuPage::MAP_LIBRARY) {
        library_lit_.reset();
    }

    // The Map library opens on the map chosen, or its first.
    if ((before == menu::MenuPage::MATCH_SETUP || before == menu::MenuPage::LOBBY) &&
        menu_.page() == menu::MenuPage::MAP_LIBRARY) {
        ui.refresh();
        if (!focus(ui, library_row_id(library_place()))) {
            spdlog::warn("the Map library's row takes no focus");
        }
    }

    // Back from the Team editor is back on the team's row.
    if (before == menu::MenuPage::TEAM_EDITOR && lists_saved_teams(menu_.page()) && !edited_row.empty()) {
        ui.refresh();
        if (!focus(ui, edited_row)) {
            spdlog::warn("the edited team's row takes no focus");
        }
    }

    // Back from Your teams is back on EDIT TEAMS.
    if (before == menu::MenuPage::TEAMS && menu_.page() == menu::MenuPage::GAME) {
        ui.refresh();
        if (!focus(ui, EDIT_TEAMS_ID)) {
            spdlog::warn("the Game page's EDIT TEAMS takes no focus");
        }
    }

    // Back from WormNET is back on its row.
    if (before == menu::MenuPage::JOIN_GAME && menu_.page() == menu::MenuPage::GAME) {
        ui.refresh();
        if (!focus(ui, WORMNET_KIND_ID)) {
            spdlog::warn("the Game page's WormNET takes no focus");
        }
    }

    // Back from Add a team over the lobby is back on Add your team, or the
    // last team once the lobby is full.
    if (before == menu::MenuPage::ADD_TEAM && menu_.page() == menu::MenuPage::LOBBY) {
        ui.refresh();
        if (!focus(ui, lobby_team_id(std::min(lobby_teams_.size(), protocol::lobby::TEAM_SLOTS - 1)))) {
            spdlog::debug("the lobby's Add your team takes no focus");
        }
    }

    // Back from the Map library or the Map editor over the lobby is back on
    // its Map row.
    if ((before == menu::MenuPage::MAP_LIBRARY || before == menu::MenuPage::MAP_EDITOR) &&
        menu_.page() == menu::MenuPage::LOBBY) {
        ui.refresh();
        if (!focus(ui, LOBBY_MAP_ID)) {
            spdlog::warn("the lobby's Map takes no focus");
        }
    }

    // Back from the scheme's rules or weapons over the lobby is back on All
    // rules or Weapons.
    if (before == menu::MenuPage::SCHEME_RULES && menu_.page() == menu::MenuPage::LOBBY) {
        ui.refresh();
        if (!focus(ui, LOBBY_RULES_ID)) {
            spdlog::warn("the lobby's All rules takes no focus");
        }
    }

    if (before == menu::MenuPage::SCHEME_WEAPONS && menu_.page() == menu::MenuPage::LOBBY) {
        ui.refresh();
        if (!focus(ui, LOBBY_WEAPONS_ID)) {
            spdlog::warn("the lobby's Weapons takes no focus");
        }
    }

    // Back from Add a team is back on the button that opened it.
    if (before == menu::MenuPage::ADD_TEAM && menu_.page() == menu::MenuPage::MATCH_SETUP) {
        show_window_classes(ui, SetupWindow::TEAMS);
        ui.refresh();
        if (!focus(ui, choices_.teams.full() ? first_team_control(choices_.teams) : std::string(ADD_TEAM_ID))) {
            spdlog::warn("Match setup's Teams window takes no focus");
        }
    }

    // Back from the Map editor or the Map library is back on the button that
    // opened it.
    if ((before == menu::MenuPage::MAP_EDITOR || before == menu::MenuPage::MAP_LIBRARY) &&
        menu_.page() == menu::MenuPage::MATCH_SETUP) {
        show_window_classes(ui, SetupWindow::MAP);
        ui.refresh();
        const std::string_view button = before == menu::MenuPage::MAP_EDITOR ? MAP_EDITOR_ID : MAP_LIBRARY_ID;
        if (!focus(ui, button)) {
            spdlog::warn("Match setup's {} takes no focus", button);
        }
    }

    // Back from the scheme's rules is back on All rules, and from its
    // weapons on Weapons.
    if (before == menu::MenuPage::SCHEME_RULES && menu_.page() == menu::MenuPage::MATCH_SETUP) {
        ui.refresh();
        if (!focus(ui, ALL_RULES_ID)) {
            spdlog::warn("Match setup's All rules takes no focus");
        }
    }

    if (before == menu::MenuPage::SCHEME_WEAPONS && menu_.page() == menu::MenuPage::MATCH_SETUP) {
        ui.refresh();
        if (!focus(ui, WEAPONS_ID)) {
            spdlog::warn("Match setup's Weapons takes no focus");
        }
    }

    if (menu::tab_of(menu_.page()) != menu::tab_of(before) && menu_.page() == menu::MenuPage::HOST_GAME &&
        opening_window_) {
        opening_focus_ = true;
    }

    // Back on a tab, the control lit as it was left is lit again. The
    // Replays page lights its row itself, by its recording, as it reads its
    // list again.
    const std::string& lit = lit_on_.at(menu::tab_index(menu::tab_of(menu_.page())));
    if (menu::tab_of(menu_.page()) != menu::tab_of(before) && menu_.page() != menu::MenuPage::REPLAYS && !lit.empty() &&
        !(menu_.page() == menu::MenuPage::HOST_GAME && opening_focus_)) {
        ui.refresh();
        if (!focus(ui, lit)) {
            spdlog::debug("the menu's {} takes no focus", lit);
        }
    }

    return request;
}

void MenuScreen::list_saved_teams(std::expected<std::vector<assets::Team>, std::string>&& saved,
                                  const game::TeamSlots& slots, rmlui::UI& ui, bool can_edit) {
    auto read = std::move(saved);
    saved_problem_ = read ? std::string() : read.error();
    saved_ = read ? std::move(*read) : std::vector<assets::Team>();
    saved_can_edit_ = can_edit;
    choices_.slots = slots;
    show_listed_teams(ui);
    ui.refresh();
    // The row lit is the first team listed, which isn't a computer team. On
    // Add a team it is the first not in the match or the lobby yet, or with
    // every one in, Create a new team where it shows. With no row, Create a
    // new team.
    const auto first = std::ranges::find_if_not(saved_, game::computer_team);
    std::optional<std::size_t> lit;
    if (first != saved_.end()) {
        lit = static_cast<std::size_t>(std::distance(saved_.begin(), first));
    }

    if (menu_.page() == menu::MenuPage::ADD_TEAM) {
        const auto free_team = menu_.holds_lobby() ? first_free_team(saved_, lobby_teams_)
                                                   : first_free_team(saved_, choices_.teams, choices_.slots);
        if (free_team || can_make_team()) {
            lit = free_team;
        }
    }

    if (lit && !focus(ui, std::format("{}{}", SAVED_ROW_ID, *lit))) {
        spdlog::warn("the saved teams' lit row takes no focus");
    }

    if (!lit && can_make_team()) {
        std::ignore = focus(ui, NEW_TEAM_ID);
    }
}

void MenuScreen::follow_lobby_teams(std::vector<wormnet::LobbyTeamRow>&& teams, rmlui::UI& ui) {
    if (teams == lobby_teams_) {
        return;
    }

    lobby_teams_ = std::move(teams);
    if (menu_.page() == menu::MenuPage::ADD_TEAM && menu_.holds_lobby()) {
        show_listed_teams(ui);
    }
}

void MenuScreen::team_brought(std::optional<std::size_t> place, rmlui::UI& ui) {
    if (menu_.page() != menu::MenuPage::ADD_TEAM || !menu_.holds_lobby()) {
        return;
    }

    if (!place) {
        sounds_.push_back(ui::Sound::REFUSED);
        return;
    }

    apply(menu::GoBack{}, ui);
    ui.refresh();
    if (!focus(ui, lobby_team_id(*place))) {
        spdlog::warn("the lobby's new team takes no focus");
    }
}

void MenuScreen::game_ended(rmlui::UI& ui) {
    if (menu_.page() == menu::MenuPage::LOBBY) {
        apply(menu::GoBack{}, ui);
    }
}

void MenuScreen::follow_opening_window(bool opening, rmlui::UI& ui) {
    if (opening != std::exchange(opening_window_, opening)) {
        opening_focus_ = true;
    }

    if (menu_.page_in(menu::MenuTab::GAME) != menu::MenuPage::HOST_GAME) {
        opening_focus_ = false;
    }

    if (!opening_focus_ || menu_.page() != menu::MenuPage::HOST_GAME) {
        return;
    }

    opening_focus_ = false;
    ui.refresh();
    const std::string_view lit = opening ? HOST_OPENING_CANCEL_ID : HOST_OPEN_ID;
    if (!focus(ui, lit)) {
        spdlog::warn("Host a game's {} takes no focus", lit);
    }
}

void MenuScreen::open_hosted_lobby(rmlui::UI& ui) {
    opening_window_ = false;
    opening_focus_ = false;
    opening_cancelled_ = false;
    if (menu_.page() == menu::MenuPage::HOST_GAME) {
        apply(menu::OpenLobby{}, ui);
    } else if (menu_.open_hosted_lobby()) {
        lit_on_.at(menu::tab_index(menu::MenuTab::GAME)).clear();
    }
}

void MenuScreen::follow_password_window(const PasswordWindow& window, rmlui::UI& ui) {
    // WA.exe's join dialog ticks with softclick.wav each second it counts down
    // to 1: the sample the focus's moves play here.
    const std::optional<std::int64_t> seconds =
        window.shown && window.left_ms ? std::optional(password_seconds(*window.left_ms)) : std::nullopt;
    const std::optional<std::int64_t> before = std::exchange(password_seconds_, seconds);
    if (seconds && before && *seconds < *before && *seconds > 0) {
        sounds_.push_back(ui::Sound::HOVER);
    }

    const bool shown = window.shown;
    if (shown != std::exchange(password_window_, shown)) {
        password_focus_ = true;
    }

    // A lobby gone has no window to follow.
    if (!menu_.holds_lobby()) {
        password_focus_ = false;
    }

    if (!password_focus_ || menu_.page() != menu::MenuPage::LOBBY) {
        return;
    }

    password_focus_ = false;
    // The page shows the window, or hides it, first.
    ui.refresh();
    const std::string_view lit = shown ? PASSWORD_ID : GAME_TAB_ID;
    if (!focus(ui, lit)) {
        spdlog::warn("the lobby's {} takes no focus", lit);
    }
}

void MenuScreen::ask_before_leaving(bool asks, rmlui::UI& ui) {
    asks_before_leaving_ = asks;
    // Gone to another tab, as by a click on it, the window goes too.
    if (leave_asked_ && (!asks || menu_.page() != menu::MenuPage::LOBBY)) {
        show_leave_window(false, ui);
    }
}

void MenuScreen::show_listed_teams(rmlui::UI& ui) const {
    if (menu_.holds_lobby()) {
        show_saved_teams(ui, saved_, lobby_teams_, saved_problem_);
        return;
    }

    show_saved_teams(ui, saved_, choices_.teams, saved_problem_, saved_can_edit_, choices_.slots);
}

void MenuScreen::drop_teams() {
    choices_.teams = game::MatchTeams();
    choices_.slots = game::TeamSlots();
    rounds_.reset();
    open_team_.reset();
    saved_.clear();
    edit_.reset();
    // The Game tab, left on the other folder's saved teams, opens afresh.
    const menu::MenuPage game_page = menu_.page_in(menu::MenuTab::GAME);
    if (lists_saved_teams(game_page) || game_page == menu::MenuPage::TEAM_EDITOR) {
        menu_.forget(menu::MenuTab::GAME);
        lit_on_.at(menu::tab_index(menu::MenuTab::GAME)).clear();
    }
}

bool MenuScreen::open_team_editor(rmlui::UI& ui) {
    const std::string lit = focused(ui);
    if (!lists_saved_teams(menu_.page()) || menu_.holds_lobby() || !saved_can_edit_ || !lit.starts_with(SAVED_ROW_ID)) {
        return false;
    }

    const std::string_view number = std::string_view(lit).substr(SAVED_ROW_ID.size());
    std::size_t place = 0;
    const auto [parsed, error] = std::from_chars(number.data(), number.data() + number.size(), place);
    if (error != std::errc() || parsed != number.data() + number.size() || place >= saved_.size()) {
        return false;
    }

    edit_.emplace(saved_[place], place);
    show_team_editor(ui, *edit_, true);
    show_editor_in_match(ui, editing_match_team());
    show_editor_way_back(ui, menu_.page() == menu::MenuPage::TEAMS ? "Your teams" : "Add a team");
    return true;
}

bool MenuScreen::shows_saved_teams() const { return lists_saved_teams(menu_.page()); }

void MenuScreen::take_saved_teams(std::span<const assets::Team> saved, const game::TeamSlots& slots) {
    saved_.assign(saved.begin(), saved.end());
    choices_.slots = slots;
}

void MenuScreen::team_saved(std::span<const assets::Team> saved, const game::TeamSlots& slots, rmlui::UI& ui) {
    if (!edit_) {
        return;
    }

    const std::size_t place = edit_->place();
    // The match's team takes the team as saved, its pictures read again.
    if (!edit_->is_new()) {
        choices_.teams.saved_again(slots.slot(place), saved[place]);
    }

    take_saved_teams(saved, slots);

    edit_.reset();
    apply(menu::GoBack{}, ui);
    show_saved_teams(ui, saved_, choices_.teams, saved_problem_, saved_can_edit_, choices_.slots);
    ui.refresh();
    if (!focus(ui, std::format("{}{}", SAVED_ROW_ID, place))) {
        spdlog::warn("the saved team's row takes no focus");
    }
}

void MenuScreen::edit_new_team(const assets::Team& team, rmlui::UI& ui) {
    const auto place = choices_.slots.new_place();
    if (!can_make_team() || !place) {
        return;
    }

    edit_.emplace(game::TeamEdit::new_team(team, *place));
    show_team_editor(ui, *edit_, true);
    show_editor_in_match(ui, false);
    show_editor_way_back(ui, menu_.page() == menu::MenuPage::TEAMS ? "Your teams" : "Add a team");
    std::ignore = apply(menu::OpenTeamEditor{}, ui);
}

void MenuScreen::team_deleted(std::span<const assets::Team> saved, const game::TeamSlots& slots, rmlui::UI& ui) {
    if (!edit_ || edit_->is_new()) {
        return;
    }

    const std::size_t place = edit_->place();
    take_saved_teams(saved, slots);
    ask_delete(false, ui);
    edit_.reset();
    std::ignore = apply(menu::GoBack{}, ui);
    show_saved_teams(ui, saved_, choices_.teams, saved_problem_, saved_can_edit_, choices_.slots);
    ui.refresh();
    // The row now in its place, or the last; with none, Create a new team.
    const std::string row = saved_.empty() ? std::string(NEW_TEAM_ID)
                                           : std::format("{}{}", SAVED_ROW_ID, std::min(place, saved_.size() - 1));
    if (!focus(ui, row) && !focus(ui, NEW_TEAM_ID)) {
        spdlog::warn("no row of the saved teams takes the focus");
    }
}

void MenuScreen::team_kept(rmlui::UI& ui) { ask_delete(false, ui); }

void MenuScreen::saved_teams_held(std::span<const assets::Team> saved) { saved_.assign(saved.begin(), saved.end()); }

void MenuScreen::saved_teams_changed(rmlui::UI& ui) {
    choices_.teams = game::MatchTeams();
    choices_.slots = game::TeamSlots();
    saved_.clear();
    // Off the Team editor, its team goes.
    if (menu_.page() == menu::MenuPage::TEAM_EDITOR) {
        std::ignore = apply(menu::GoBack{}, ui);
    }
}

void MenuScreen::ask_delete(bool asking, rmlui::UI& ui) {
    delete_asked_ = asking;
    show_delete_asked(ui, asking);
    ui.refresh();
    if (!focus(ui, asking ? TEAM_DELETE_CANCEL_ID : DELETE_TEAM_ID)) {
        spdlog::warn("the Team editor's {} takes no focus", asking ? "window" : "DELETE TEAM");
    }
}

bool MenuScreen::editing_match_team() const {
    return edit_ && !edit_->is_new() && choices_.teams.has(choices_.slots.slot(edit_->place()));
}

bool MenuScreen::can_make_team() const {
    return lists_saved_teams(menu_.page()) && !menu_.holds_lobby() && saved_can_edit_ && saved_problem_.empty() &&
           choices_.slots.new_place().has_value();
}

bool MenuScreen::list_own_graves(std::vector<game::OwnGrave>&& graves, rmlui::UI& ui) {
    if (!edit_) {
        return false;
    }

    const bool lost = edit_->list_own_graves(std::move(graves));
    show_team_editor(ui, *edit_, false);
    return lost;
}

bool MenuScreen::list_team_flags(const std::vector<game::ListedFlag>& flags) {
    return edit_ && edit_->list_flags(flags);
}

void MenuScreen::list_team_sounds(std::vector<game::TeamSound>&& banks, std::vector<game::TeamSound>&& fanfares,
                                  rmlui::UI& ui) {
    if (!edit_) {
        return;
    }

    edit_->list_sounds(std::move(banks), std::move(fanfares));
    show_team_editor(ui, *edit_, false);
}

void MenuScreen::give_random_names(const std::array<std::uint32_t, assets::TEAM_WORM_COUNT>& draws, rmlui::UI& ui) {
    const std::vector<std::size_t> worms = std::exchange(names_asked_, {});
    if (!edit_ || worms.empty()) {
        return;
    }

    for (std::size_t asked = 0; asked < worms.size() && asked < draws.size(); ++asked) {
        edit_->type_name(worms[asked], game::random_name(draws.at(asked)));
    }

    show_team_editor(ui, *edit_, true);
    // The player types on after the lit field's new name.
    ui.caret_after_text();
}

std::optional<game::TeamSample> MenuScreen::take_sample_due() { return std::exchange(sample_due_, std::nullopt); }

void MenuScreen::add_saved_team(std::size_t place, rmlui::UI& ui) {
    // Your teams lists the same teams, to edit only, and the app brings the
    // one chosen over the lobby.
    if (menu_.page() != menu::MenuPage::ADD_TEAM || menu_.holds_lobby() || place >= saved_.size() ||
        !choices_.teams.add(saved_[place], choices_.slots.slot(place))) {
        return;
    }

    open_team_.reset();
    apply(menu::GoBack{}, ui);
    show_window_classes(ui, SetupWindow::TEAMS);
    ui.refresh();
    if (!focus(ui, team_row_id(choices_.teams.teams().size() - 1))) {
        spdlog::warn("Match setup's new team takes no focus");
    }
}

ScreenRequest MenuScreen::apply_scheme_window(const SchemeWindowAction& action, rmlui::UI& ui) {
    const std::optional<std::string>& file = choices_.scheme.file();
    switch (action.ask) {
    case SchemeWindowAsk::SAVE_AS:
        if (!scheme_window_) {
            // On the name the scheme box shows, as WA's Save takes its text.
            const std::optional<std::string>& named = choices_.scheme.named_file();
            switch_scheme_window(
                SchemeWindow{.kind = SchemeWindow::Kind::SAVE,
                             .name = named ? filesystem::utf8_file_name(*named).value_or(std::string()) : std::string(),
                             .asks_over = false,
                             .refused = std::nullopt},
                SCHEME_NAME_ID, ui);
        }

        return ScreenRequest::NONE;
    case SchemeWindowAsk::DELETE:
        // DELETE is off but for a file, as WA's is.
        if (!scheme_window_ && file) {
            switch_scheme_window(SchemeWindow{.kind = SchemeWindow::Kind::DELETE,
                                              .name = std::string(),
                                              .asks_over = false,
                                              .refused = std::nullopt},
                                 DELETE_CANCEL_ID, ui);
        }

        return ScreenRequest::NONE;
    case SchemeWindowAsk::CANCEL:
        if (scheme_window_) {
            switch_scheme_window(
                std::nullopt, scheme_window_->kind == SchemeWindow::Kind::SAVE ? SAVE_SCHEME_ID : DELETE_SCHEME_ID, ui);
        }

        return ScreenRequest::NONE;
    case SchemeWindowAsk::DELETE_FILE:
        return scheme_window_ && scheme_window_->kind == SchemeWindow::Kind::DELETE ? ScreenRequest::DELETE_SCHEME
                                                                                    : ScreenRequest::NONE;
    case SchemeWindowAsk::NAME:
    case SchemeWindowAsk::SAVE:
        break;
    }

    if (!scheme_window_ || scheme_window_->kind != SchemeWindow::Kind::SAVE) {
        return ScreenRequest::NONE;
    }

    SchemeWindow& window = *scheme_window_;
    if (action.typed && *action.typed != window.name) {
        // Another name takes back the question and the refusal.
        window.name = *action.typed;
        window.asks_over = false;
        window.refused.reset();
    }

    if (action.ask == SchemeWindowAsk::NAME) {
        app::show_scheme_window(ui, scheme_window_);
        return ScreenRequest::NONE;
    }

    auto name = game::user_scheme_name(window.name);
    if (!name) {
        window.refused = name.error();
        sounds_.push_back(ui::Sound::REFUSED);
        app::show_scheme_window(ui, scheme_window_);
        return ScreenRequest::NONE;
    }

    scheme_save_ = SchemeSave{.name = std::move(*name), .over = window.asks_over};
    return ScreenRequest::SAVE_SCHEME;
}

ScreenRequest MenuScreen::apply_map_files(const MapFilesAction& action, rmlui::UI& ui) {
    // A colour map of a size no match plays isn't saved: it wouldn't load again.
    if (action.ask == MapFilesAsk::SAVE_AS && map_edit_ && map_edit_->unplayable_size()) {
        sounds_.push_back(ui::Sound::REFUSED);
        return ScreenRequest::NONE;
    }

    const std::optional<MapFilesWindow::Kind> before = map_files_.kind();
    const MapFilesWindow::Request request = map_files_.apply(action);
    if (map_files_.refused() && action.ask == MapFilesAsk::SAVE) {
        sounds_.push_back(ui::Sound::REFUSED);
    }

    show_map_files(ui, map_files_);
    if (map_files_.kind() != before) {
        // The page shows the window, or hides it, first.
        ui.refresh();
        light_map_files(before, ui);
    }

    switch (request) {
    case MapFilesWindow::Request::NONE:
        return ScreenRequest::NONE;
    case MapFilesWindow::Request::LIST:
        return ScreenRequest::LIST_SAVED_MAPS;
    case MapFilesWindow::Request::LOAD:
        return ScreenRequest::LOAD_SAVED_MAP;
    case MapFilesWindow::Request::SAVE:
        // WA.exe's Save cuts a colour map of too many colours first.
        if (map_edit_ && map_edit_->too_many_colours()) {
            map_edit_->cut_colours();
            show_map_editor(ui, *map_edit_);
        }
        return ScreenRequest::SAVE_MAP;
    case MapFilesWindow::Request::DELETE:
        return ScreenRequest::DELETE_SAVED_MAP;
    case MapFilesWindow::Request::IMPORT_LIST:
        return ScreenRequest::LIST_IMPORT_PICTURES;
    }

    return ScreenRequest::NONE;
}

void MenuScreen::light_map_files(std::optional<MapFilesWindow::Kind> before, rmlui::UI& ui) {
    std::string lit;
    if (!map_files_.kind()) {
        lit = before == MapFilesWindow::Kind::SAVE     ? SAVE_MAP_ID
              : before == MapFilesWindow::Kind::IMPORT ? IMPORT_MAP_ID
                                                       : LOAD_MAP_ID;
    } else if (*map_files_.kind() == MapFilesWindow::Kind::FIT) {
        lit = MAP_FIT_STRETCH_ID;
    } else if (*map_files_.kind() == MapFilesWindow::Kind::SAVE) {
        lit = MAP_NAME_ID;
    } else if (*map_files_.kind() == MapFilesWindow::Kind::DELETE) {
        lit = MAP_DELETE_CANCEL_ID;
    } else {
        // Back from the question, on the row it asked of.
        const auto rows = map_files_.rows();
        const auto asked = std::ranges::find_if(rows, [this](const game::SavedMapEntry& row) {
            return row.kind == game::SavedMapKind::MAP && row.name == map_files_.file();
        });
        lit = before == MapFilesWindow::Kind::DELETE && asked != rows.end()
                  ? saved_map_row_id(static_cast<std::size_t>(asked - rows.begin()))
                  : std::string(FILES_CANCEL_ID);
    }

    if (!focus(ui, lit)) {
        spdlog::warn("the Map editor's {} takes no focus", lit);
    }
}

void MenuScreen::show_saved_maps(std::vector<game::SavedMapEntry> rows, rmlui::UI& ui) {
    if (map_files_.kind() != MapFilesWindow::Kind::LIST && map_files_.kind() != MapFilesWindow::Kind::IMPORT) {
        return;
    }

    map_files_.list(std::move(rows));
    show_map_files(ui, map_files_);
    ui.refresh();
    const std::string lit = map_files_.rows().empty() ? std::string(FILES_CANCEL_ID) : saved_map_row_id(0);
    if (!focus(ui, lit)) {
        spdlog::warn("the Map editor's {} takes no focus", lit);
    }
}

void MenuScreen::show_import_pictures(std::vector<std::string> names, rmlui::UI& ui) {
    std::vector<game::SavedMapEntry> rows;
    rows.reserve(names.size());
    for (std::string& name : names) {
        rows.push_back(game::SavedMapEntry{.kind = game::SavedMapKind::MAP, .name = std::move(name)});
    }

    show_saved_maps(std::move(rows), ui);
}

void MenuScreen::import_picture_read(assets::RgbPicture&& picture, rmlui::UI& ui) {
    if (!map_edit_) {
        return;
    }

    const std::optional<MapFilesWindow::Kind> before = map_files_.kind();
    map_files_.picture_read(std::move(picture));
    show_map_files(ui, map_files_);
    if (map_files_.kind() != before) {
        ui.refresh();
        light_map_files(before, ui);
    }
}

void MenuScreen::import_picture_unread(rmlui::UI& ui) {
    map_files_.unread();
    show_map_files(ui, map_files_);
}

void MenuScreen::cut_import_picture(rmlui::UI& ui) {
    if (!map_edit_ || map_files_.work() != MapFilesWindow::Work::CUT || !map_files_.picture()) {
        return;
    }

    map_edit_->import_picture(assets::import_picture(*map_files_.picture(), map_files_.fit()));
    show_map_editor(ui, *map_edit_);
    const std::optional<MapFilesWindow::Kind> before = map_files_.kind();
    map_files_.imported();
    show_map_files(ui, map_files_);
    ui.refresh();
    light_map_files(before == MapFilesWindow::Kind::FIT ? MapFilesWindow::Kind::IMPORT : before, ui);
}

void MenuScreen::saved_map_loaded(game::MapEdit&& map, rmlui::UI& ui) {
    if (!map_edit_ || map_files_.kind() != MapFilesWindow::Kind::LIST) {
        return;
    }

    map_edit_ = std::move(map);
    show_map_editor(ui, *map_edit_);
    map_files_.done(filesystem::utf8_file_name(map_files_.file()).value_or(map_files_.file()));
    show_map_files(ui, map_files_);
    ui.refresh();
    if (!focus(ui, LOAD_MAP_ID)) {
        spdlog::warn("the Map editor's {} takes no focus", LOAD_MAP_ID);
    }
}

void MenuScreen::ask_save_map_over(rmlui::UI& ui) {
    map_files_.ask_over();
    show_map_files(ui, map_files_);
}

void MenuScreen::map_saved(rmlui::UI& ui) {
    if (map_files_.kind() != MapFilesWindow::Kind::SAVE) {
        return;
    }

    map_files_.done(map_files_.typed());
    show_map_files(ui, map_files_);
    ui.refresh();
    if (!focus(ui, SAVE_MAP_ID)) {
        spdlog::warn("the Map editor's {} takes no focus", SAVE_MAP_ID);
    }
}

void MenuScreen::saved_map_deleted(rmlui::UI& ui) {
    map_files_.deleted();
    show_map_files(ui, map_files_);
}

void MenuScreen::switch_scheme_window(std::optional<SchemeWindow> window, std::string_view lit, rmlui::UI& ui) {
    scheme_window_ = std::move(window);
    scheme_save_.reset();
    app::show_scheme_window(ui, scheme_window_);
    // The page shows the window, or hides it, first.
    ui.refresh();
    if (!focus(ui, lit)) {
        spdlog::warn("Match setup's {} takes no focus", lit);
    }
}

void MenuScreen::ask_save_over(rmlui::UI& ui) {
    scheme_save_.reset();
    if (!scheme_window_) {
        return;
    }

    scheme_window_->asks_over = true;
    app::show_scheme_window(ui, scheme_window_);
}

void MenuScreen::scheme_saved(rmlui::UI& ui) {
    if (!scheme_save_) {
        return;
    }

    choices_.scheme.saved_as(scheme_save_->name);
    show_match_setup(ui, choices_.scheme);
    switch_scheme_window(std::nullopt, SAVE_SCHEME_ID, ui);
}

void MenuScreen::scheme_deleted(bool deleted, rmlui::UI& ui) {
    if (deleted) {
        choices_.scheme.file_deleted();
        show_match_setup(ui, choices_.scheme);
    }

    // DELETE is off once the file is gone.
    switch_scheme_window(std::nullopt, deleted ? SAVE_SCHEME_ID : DELETE_SCHEME_ID, ui);
}

std::vector<std::string> MenuScreen::step_scheme(const assets::BuiltinSchemes& builtins,
                                                 std::span<const game::UserScheme> files, rmlui::UI& ui) {
    std::vector<std::string> passed = choices_.scheme.step(builtins, scheme_way_, files);
    show_match_setup(ui, choices_.scheme);
    return passed;
}

void MenuScreen::read_builtin_scheme(const assets::BuiltinSchemes& builtins, rmlui::UI& ui) {
    choices_.scheme.read_builtin(builtins);
    show_match_setup(ui, choices_.scheme);
}

void MenuScreen::new_map(std::uint32_t seed, rmlui::UI& ui) {
    choices_.map = game::seeded_map(seed);
    show_map_kind(ui, *choices_.map);
}

std::optional<std::string_view> MenuScreen::library_seed_wanted(std::size_t place) const {
    if (menu_.page() != menu::MenuPage::MAP_LIBRARY || place >= library_maps_.size()) {
        return std::nullopt;
    }

    const std::string_view name = library_maps_[place];
    const std::optional<game::LibraryMap> chosen = chosen_library_map();
    if ((library_lit_ && library_lit_->name == name) || (chosen && chosen->name == name)) {
        return std::nullopt;
    }

    return name;
}

void MenuScreen::light_library_map(std::size_t place, std::optional<std::uint32_t> seed) {
    if (menu_.page() != menu::MenuPage::MAP_LIBRARY || place >= library_maps_.size()) {
        return;
    }

    const std::string_view name = library_maps_[place];
    if (library_lit_ && library_lit_->name == name) {
        return;
    }

    // The map chosen already shows as the game will play it.
    const std::optional<game::LibraryMap> chosen = chosen_library_map();
    if (chosen && chosen->name == name) {
        library_lit_ = *chosen;
    } else if (seed) {
        library_lit_ = game::LibraryMap{.name = std::string(name), .seed = *seed};
    }
}

void MenuScreen::follow_lobby_map(LobbyMap&& map) { lobby_map_ = std::move(map); }

void MenuScreen::follow_lobby_scheme(const game::MatchScheme& scheme, rmlui::UI& ui) {
    if (lobby_scheme_ == scheme) {
        return;
    }

    lobby_scheme_ = scheme;
    if (!menu_.holds_lobby()) {
        return;
    }

    if (menu_.page() == menu::MenuPage::SCHEME_RULES) {
        show_scheme_rules(ui, lobby_scheme_, rules_section_, true, shows_wormhead_tab());
    } else if (menu_.page() == menu::MenuPage::SCHEME_WEAPONS) {
        show_scheme_weapons(ui, lobby_scheme_, weapon_value_, weapon_lit_, true);
    }
}

void MenuScreen::follow_lobby_wormhead(bool wormhead, rmlui::UI& ui) {
    if (lobby_wormhead_ == wormhead) {
        return;
    }

    lobby_wormhead_ = wormhead;
    if (!menu_.holds_lobby()) {
        return;
    }

    const bool show_wormhead = shows_wormhead_tab();
    const bool left_wormhead = !show_wormhead && rules_section_ == WORMHEAD_SECTION;
    if (left_wormhead) {
        rules_section_ = match_setup::RuleGroup::GAME;
    }

    if (menu_.page() == menu::MenuPage::SCHEME_RULES) {
        show_scheme_rules(ui, lobby_scheme_, rules_section_, true, show_wormhead);
        show_scheme_tabs(ui, scheme_tab_of(rules_section_), show_wormhead);
        if (left_wormhead) {
            ui.refresh();
            if (!focus(ui, first_rule_id(rules_section_))) {
                spdlog::warn("the scheme's rules' {} takes no focus", first_rule_id(rules_section_));
            }
        }
    } else if (menu_.page() == menu::MenuPage::SCHEME_WEAPONS) {
        show_scheme_tabs(ui, WEAPONS_TAB, show_wormhead);
    }
}

bool MenuScreen::takes_lit_card(std::string_view name) const {
    return name != chosen_library_name() && library_lit_ && library_lit_->name == name;
}

std::optional<std::string_view> MenuScreen::library_pick_seed_wanted() const {
    return library_pick_ && !takes_lit_card(*library_pick_) ? library_pick_ : std::nullopt;
}

std::optional<game::LibraryMap> MenuScreen::choose_library_map(std::optional<std::uint32_t> seed, rmlui::UI& ui) {
    const std::optional<std::string_view> picked = std::exchange(library_pick_, std::nullopt);
    if (!picked || menu_.page() != menu::MenuPage::MAP_LIBRARY) {
        return std::nullopt;
    }

    // The map the card shows is the one chosen, its objects and all. WA.exe's
    // lists pick whatever entry they showed, and each pick draws a new seed,
    // so the map chosen already, chosen again, takes `seed`.
    const std::string_view name = *picked;
    game::LibraryMap chosen;
    if (library_lit_ && takes_lit_card(name)) {
        chosen = *library_lit_;
    } else if (seed) {
        chosen = game::LibraryMap{.name = std::string(name), .seed = *seed};
    } else {
        return std::nullopt;
    }

    if (!menu_.holds_lobby()) {
        choices_.map = chosen;
        spdlog::info("the match's map is the library's {}", name);
    }

    apply(menu::GoBack{}, ui);
    return chosen;
}

std::string_view MenuScreen::chosen_library_name() const {
    if (menu_.holds_lobby()) {
        return lobby_map_.name;
    }

    const auto* chosen = choices_.map ? std::get_if<game::LibraryMap>(&*choices_.map) : nullptr;
    return chosen != nullptr ? std::string_view(chosen->name) : std::string_view();
}

std::optional<game::LibraryMap> MenuScreen::chosen_library_map() const {
    if (menu_.holds_lobby()) {
        return lobby_map_.seed && !lobby_map_.name.empty()
                   ? std::optional(game::LibraryMap{.name = lobby_map_.name, .seed = *lobby_map_.seed})
                   : std::nullopt;
    }

    const auto* chosen = choices_.map ? std::get_if<game::LibraryMap>(&*choices_.map) : nullptr;
    return chosen != nullptr ? std::optional(*chosen) : std::nullopt;
}

std::size_t MenuScreen::library_place() const {
    const auto found = std::ranges::find(library_maps_, chosen_library_name());
    return found == library_maps_.end() ? 0 : static_cast<std::size_t>(found - library_maps_.begin());
}

void MenuScreen::roll_map(std::uint32_t seed, std::uint32_t object_seed, rmlui::UI& ui) {
    if (!map_edit_) {
        return;
    }

    map_edit_->roll(rolled_shape_, seed, object_seed);
    show_map_editor(ui, *map_edit_);
}

bool MenuScreen::awaits_shopper_map(const shopper_map_generator::ShopperMapRequest& map) const {
    return map_edit_ && map_edit_->making() == map;
}

ScreenRequest MenuScreen::shopper_map_made(const shopper_map_generator::ShopperMapRequest& map,
                                           std::optional<std::vector<std::uint8_t>> land, rmlui::UI& ui) {
    if (!map_edit_ || !awaits_shopper_map(map)) {
        return ScreenRequest::NONE;
    }

    const bool made = land.has_value();
    map_edit_->take_shopper_land(std::move(land));
    show_map_editor(ui, *map_edit_);
    const std::string action = std::exchange(waiting_action_, {});
    // Another tab keeps the map, unused.
    if (!made || action.empty() || menu_.page() != menu::MenuPage::MAP_EDITOR) {
        return ScreenRequest::NONE;
    }

    return apply_action(action, ui);
}

void MenuScreen::show_rule_section(RulesSection section, rmlui::UI& ui) {
    rules_section_ = section;
    const bool show_wormhead = shows_wormhead_tab();
    show_scheme_rules(ui, active_scheme(), rules_section_, menu_.holds_lobby(), show_wormhead);
    show_scheme_tabs(ui, scheme_tab_of(rules_section_), show_wormhead);
    // The group's rows are there from the next update.
    ui.refresh();
    if (!focus(ui, first_rule_id(rules_section_))) {
        spdlog::warn("the scheme's rules' {} takes no focus", first_rule_id(rules_section_));
    }
}

void MenuScreen::show_weapon_value(match_setup::WeaponValue value, rmlui::UI& ui) {
    weapon_value_ = value;
    show_scheme_weapons(ui, active_scheme(), weapon_value_, weapon_lit_, menu_.holds_lobby());
}

void MenuScreen::follow_focus(const rmlui::UI& ui) {
    // Quit has no id, as the sections have none.
    std::string lit = focused(ui);
    // Say left some other way than Back, as by a click, goes back to the
    // tab the next time.
    if (lit != SAY_ID) {
        before_say_.clear();
    }

    if (!lit.empty() && !lit.starts_with(TAB_ID_START)) {
        lit_on_.at(menu::tab_index(menu::tab_of(menu_.page()))) = std::move(lit);
    }
}

void MenuScreen::follow_lit_weapon(rmlui::UI& ui) {
    if (menu_.page() != menu::MenuPage::SCHEME_WEAPONS) {
        return;
    }

    std::string lit = lit_weapon(focused(ui), weapon_lit_);
    if (lit == weapon_lit_) {
        return;
    }

    weapon_lit_ = std::move(lit);
    show_lit_weapon(ui, active_scheme(), weapon_lit_);
}

void MenuScreen::follow_typing(rmlui::UI& ui) {
    if (menu_.page() != menu::MenuPage::WELCOME) {
        return;
    }

    const bool typing = ui.text_field_focused();
    if (typing == typing_) {
        return;
    }

    typing_ = typing;
    show_welcome_typing(ui, typing);
}

void MenuScreen::follow_lit_control(std::string_view about, rmlui::UI& ui) {
    if (menu_.page() != menu::MenuPage::MATCH_SETUP || about.empty()) {
        return;
    }

    show_window_classes(ui, window_of(about));
}

bool MenuScreen::switch_window(const menu::MenuAction& action, rmlui::UI& ui) {
    const bool next = std::holds_alternative<menu::NextSection>(action);
    const bool section = next || std::holds_alternative<menu::PreviousSection>(action);
    if (!section) {
        return false;
    }

    // The scheme's tabs: WA's rule groups, its weapons, and (when enabled)
    // WORMHEAD rules, going round.
    constexpr match_setup::RuleGroup FIRST_GROUP = match_setup::RULE_GROUPS.front();
    constexpr match_setup::RuleGroup LAST_GROUP = match_setup::RULE_GROUPS.back();
    const bool show_wormhead = shows_wormhead_tab();
    if (menu_.page() == menu::MenuPage::SCHEME_RULES) {
        if (rules_section_ == WORMHEAD_SECTION) {
            if (next || !show_wormhead) {
                show_rule_section(FIRST_GROUP, ui);
            } else {
                apply(menu::OpenSchemeWeapons{}, ui);
            }
        } else {
            const auto group = std::get<match_setup::RuleGroup>(rules_section_);
            if (group == LAST_GROUP && next) {
                apply(menu::OpenSchemeWeapons{}, ui);
            } else if (group == FIRST_GROUP && !next) {
                if (show_wormhead) {
                    show_rule_section(WORMHEAD_SECTION, ui);
                } else {
                    apply(menu::OpenSchemeWeapons{}, ui);
                }
            } else {
                show_rule_section(step_round(match_setup::RULE_GROUPS, group, next), ui);
            }
        }

        sounds_.push_back(ui::Sound::CLICK);
        return true;
    }

    if (menu_.page() == menu::MenuPage::SCHEME_WEAPONS) {
        apply(menu::OpenSchemeRules{}, ui);
        if (next) {
            show_rule_section(show_wormhead ? WORMHEAD_SECTION : RulesSection(FIRST_GROUP), ui);
        } else {
            show_rule_section(LAST_GROUP, ui);
        }

        sounds_.push_back(ui::Sound::CLICK);
        return true;
    }

    if (menu_.page() != menu::MenuPage::MATCH_SETUP) {
        return false;
    }

    // The window right of the lit one, or left of it, going round.
    if (light_window(ui, step_round(SETUP_WINDOWS, window_of(focused(ui)), next), choices_.teams,
                     rounds_.has_value())) {
        sounds_.push_back(ui::Sound::CLICK);
    }

    return true;
}

void MenuScreen::press(const menu::MenuAction& action, rmlui::UI& ui) {
    if (switch_window(action, ui) || ask_leave(action, ui) || close_map_window(action, ui) ||
        close_remove_window(action, ui) || back_between_rounds(action, ui)) {
        return;
    }

    const menu::MenuPage before = menu_.page();
    apply(action, ui);
    if (menu_.page() != before) {
        sounds_.push_back(ui::Sound::CLICK);
    }
}

std::vector<ui::Sound> MenuScreen::take_sounds() { return std::exchange(sounds_, {}); }

bool MenuScreen::back_between_rounds(const menu::MenuAction& action, rmlui::UI& ui) {
    if (!rounds_ || menu_.page() != menu::MenuPage::MATCH_SETUP || !std::holds_alternative<menu::GoBack>(action)) {
        return false;
    }

    // Once the match is over nothing is lost: back ends it at once.
    if (rounds_->played.match_over || focused(ui) == END_MATCH_ID) {
        end_rounds(ui);
        sounds_.push_back(ui::Sound::CLICK);
        return true;
    }

    show_window_classes(ui, SetupWindow::TEAMS);
    if (focus(ui, END_MATCH_ID)) {
        sounds_.push_back(ui::Sound::HOVER);
    } else {
        spdlog::warn("Match setup's {} takes no focus", END_MATCH_ID);
    }

    return true;
}

void MenuScreen::end_rounds(rmlui::UI& ui) {
    rounds_.reset();
    show_match_setup(ui, choices_.scheme);
    show_match_teams(ui, choices_.teams, open_team_, nullptr);
    show_match_rounds(ui, nullptr, choices_.teams);
    ui.refresh();
    if (!focus(ui, START_MATCH_ID)) {
        spdlog::warn("Match setup's {} takes no focus", START_MATCH_ID);
    }
}

void MenuScreen::jump_to_say(rmlui::UI& ui) {
    std::string lit = focused(ui);
    if (lit == SAY_ID) {
        return;
    }

    if (!focus(ui, SAY_ID)) {
        spdlog::warn("the lobby's {} takes no focus", SAY_ID);
        return;
    }

    before_say_ = std::move(lit);
}

bool MenuScreen::ask_leave(const menu::MenuAction& action, rmlui::UI& ui) {
    if (menu_.page() != menu::MenuPage::LOBBY || (!asks_before_leaving_ && !leave_asked_)) {
        return false;
    }

    const bool back = std::holds_alternative<menu::GoBack>(action);
    if (!back) {
        return leave_asked_;
    }

    show_leave_window(!leave_asked_, ui);
    sounds_.push_back(ui::Sound::CLICK);
    return true;
}

void MenuScreen::show_leave_window(bool shown, rmlui::UI& ui) {
    leave_asked_ = shown;
    std::string lit = shown ? focused(ui) : std::exchange(before_leave_, {});
    show_leave_question(ui, shown);
    if (menu_.page() != menu::MenuPage::LOBBY) {
        return;
    }

    // The page shows the window, or hides it, first.
    ui.refresh();
    if (shown) {
        before_leave_ = std::move(lit);
        if (!focus(ui, STAY_ID)) {
            spdlog::warn("the lobby's {} takes no focus", STAY_ID);
        }

        return;
    }

    if ((lit.empty() || !focus(ui, lit)) && !focus(ui, GAME_TAB_ID)) {
        spdlog::warn("the lobby's {} takes no focus", GAME_TAB_ID);
    }
}

void MenuScreen::switch_map_window(bool shown, rmlui::UI& ui) {
    map_window_ = shown;
    show_map_window(ui, shown);
    if (menu_.page() != menu::MenuPage::LOBBY) {
        return;
    }

    // The page shows the window, or hides it, first.
    ui.refresh();
    const std::string_view lit = shown ? MAP_WINDOW_FIRST_ID : LOBBY_MAP_ID;
    if (!focus(ui, lit)) {
        spdlog::warn("the lobby's {} takes no focus", lit);
    }
}

bool MenuScreen::close_map_window(const menu::MenuAction& action, rmlui::UI& ui) {
    if (!map_window_ || menu_.page() != menu::MenuPage::LOBBY) {
        return false;
    }

    if (std::holds_alternative<menu::GoBack>(action)) {
        switch_map_window(false, ui);
        sounds_.push_back(ui::Sound::CLICK);
    }

    return true;
}

void MenuScreen::show_remove_window(std::optional<std::string>&& nick, rmlui::UI& ui) {
    const bool shown = nick.has_value();
    std::string lit = shown ? focused(ui) : std::exchange(before_remove_, {});
    remove_asked_ = std::move(nick);
    show_remove_question(ui, remove_asked_ ? std::optional<std::string_view>(*remove_asked_) : std::nullopt);
    if (menu_.page() != menu::MenuPage::LOBBY) {
        return;
    }

    // The page shows the window, or hides it, first.
    ui.refresh();
    if (shown) {
        before_remove_ = std::move(lit);
        if (!focus(ui, KEEP_PLAYER_ID)) {
            spdlog::warn("the lobby's {} takes no focus", KEEP_PLAYER_ID);
        }

        return;
    }

    if ((lit.empty() || !focus(ui, lit)) && !focus(ui, GAME_TAB_ID)) {
        spdlog::warn("the lobby's {} takes no focus", GAME_TAB_ID);
    }
}

bool MenuScreen::close_remove_window(const menu::MenuAction& action, rmlui::UI& ui) {
    if (!remove_asked_ || menu_.page() != menu::MenuPage::LOBBY) {
        return false;
    }

    if (std::holds_alternative<menu::GoBack>(action)) {
        show_remove_window(std::nullopt, ui);
        sounds_.push_back(ui::Sound::CLICK);
    }

    return true;
}

void MenuScreen::follow_removable_players(std::vector<std::string>&& nicks, rmlui::UI& ui) {
    removable_ = std::move(nicks);
    // The player went, or the lobby can't send it away now.
    if (remove_asked_ && !std::ranges::contains(removable_, *remove_asked_)) {
        show_remove_window(std::nullopt, ui);
    }
}

std::string MenuScreen::take_player_removed() { return std::exchange(removed_, {}); }

void MenuScreen::leave_say(rmlui::UI& ui) {
    const std::string before = std::exchange(before_say_, {});
    if ((before.empty() || !focus(ui, before)) && !focus(ui, GAME_TAB_ID)) {
        spdlog::warn("the lobby's {} takes no focus", GAME_TAB_ID);
        return;
    }

    sounds_.push_back(ui::Sound::HOVER);
}

std::expected<void, std::string> MenuScreen::show(rmlui::UI& ui, menu::MenuPage page) const {
    // The model is the interface's, and an earlier menu's scheme may be in it.
    if (page == menu::MenuPage::MATCH_SETUP) {
        show_match_setup(ui, choices_.scheme);
        show_match_teams(ui, choices_.teams, open_team_, rounds_ ? &*rounds_ : nullptr);
        show_match_rounds(ui, rounds_ ? &*rounds_ : nullptr, choices_.teams);
        show_map_kind(ui, choices_.map.value_or(game::seeded_map(0)));
    }

    const bool show_wormhead = shows_wormhead_tab();
    const RulesSection shown_section = !show_wormhead && rules_section_ == WORMHEAD_SECTION
                                           ? RulesSection(match_setup::RuleGroup::GAME)
                                           : rules_section_;
    if (page == menu::MenuPage::SCHEME_RULES) {
        show_scheme_rules(ui, active_scheme(), shown_section, menu_.holds_lobby(), show_wormhead);
    }

    if (page == menu::MenuPage::MAP_EDITOR && map_edit_) {
        show_map_editor(ui, *map_edit_);
    }

    if (page == menu::MenuPage::MAP_LIBRARY) {
        const std::string_view chosen = chosen_library_name();
        show_map_library(ui, library_maps_, chosen.empty() ? std::nullopt : std::optional(chosen), menu_.holds_lobby());
    }

    if (page == menu::MenuPage::SCHEME_WEAPONS) {
        show_scheme_weapons(ui, active_scheme(), weapon_value_, weapon_lit_, menu_.holds_lobby());
    }

    // The page opens on the scheme.
    ui.set_page_class(TEAMS_WINDOW_CLASS, false);
    ui.set_page_class(MAP_WINDOW_CLASS, false);

    if (auto shown = ui.show(PAGE_NAME, folder_ / page_file(page), rmlui::PageLayer::MENU); !shown) {
        return shown;
    }

    // Only once the page is there: one that fails leaves the menu, and its
    // title line, where they were.
    show_sections(ui, page);
    // Match setup's windows are the title line's sections, and the scheme's
    // tabs: its rules' groups and its weapons.
    if (page == menu::MenuPage::MATCH_SETUP) {
        show_setup_windows(ui, SetupWindow::SCHEME);
    }

    if (page == menu::MenuPage::SCHEME_RULES) {
        show_scheme_tabs(ui, scheme_tab_of(shown_section), show_wormhead);
    }

    if (page == menu::MenuPage::SCHEME_WEAPONS) {
        show_scheme_tabs(ui, WEAPONS_TAB, show_wormhead);
    }

    return {};
}

}  // namespace wh::app
