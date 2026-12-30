// SPDX-License-Identifier: GPL-3.0-or-later
#include <controls/control_asked.hh>
#include <match/match_rounds.hh>
#include <pages/add_team_page.hh>
#include <pages/controls_page.hh>
#include <pages/hints_page.hh>
#include <pages/host_game_page.hh>
#include <pages/join_game_page.hh>
#include <pages/lobby_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/map_library_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/replays_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/scheme_window.hh>
#include <pages/sections_page.hh>
#include <pages/settings_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/version_line.hh>
#include <pages/welcome_page.hh>
#include <pages/welcome_shown.hh>
#include <screens/menu_screen.hh>
#include <screens/screen_request.hh>

#include <wh/app/settings.hh>
#include <wh/app/version.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/maps/ltri_picture.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/colour_cut.hh>
#include <wh/assets/pictures/rgb.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/game/replays/replay_map.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/game/teams/random_names.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/ids/weapon.hh>
#include <wh/ids/weapon_icons.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/menu/menu.hh>
#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>
#include <wh/protocol/lobby/chat_box.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/shown_text.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/shopper_map_generator/shopper_map.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/listed_game.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>
#include <wh/wormnet/server/listed_room.hh>

#include <support/builtin_schemes_program.hh>
#include <support/captured_logs.hh>
#include <support/offscreen.hh>
#include <support/shown_words.hh>
#include <support/temp_folder.hh>
#include <support/weapon_icons_program.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_string.hpp>

#include <spdlog/common.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <map>
#include <optional>
#include <regex>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using Catch::Matchers::ContainsSubstring;
using wh::app::LobbyMap;
using wh::app::MenuScreen;
using wh::app::SchemeSave;
using wh::app::ScreenRequest;
using wh::app::Settings;
using Volume = Settings::Sound::Volume;
using wh::game::ReplayEntry;
using wh::menu::MenuPage;
using wh::menu::MenuTab;
using wh::rmlui::PageLayer;
using wh::rmlui::UI;
using wh::rmlui::test::shown_words;
using wh::sdl::base_folder;
using wh::sdl::create_gpu_device;
using wh::sdl::create_swapchain;
using wh::sdl::create_window;
using wh::sdl::gpu_available;
using wh::sdl::GpuDevice;
using wh::sdl::Swapchain;
using wh::sdl::Video;
using wh::sdl::Window;
using wh::sdl::WindowMode;
using wh::sdl::WindowState;
using wh::testing::CapturedLogs;
using wh::testing::TempFolder;
using wh::ui::ActionChanged;
using wh::ui::Event;
using wh::ui::Key;
using wh::ui::KeyChanged;
using wh::ui::PointerButton;
using wh::ui::PointerButtonChanged;
using wh::ui::PointerMoved;
using wh::ui::Sound;
using wh::ui::TextTyped;
using wh::ui::UIAction;

namespace {

constexpr KeyChanged KEY_A_DOWN{.key = Key::A, .down = true};
constexpr KeyChanged UP_DOWN{.key = Key::UP, .down = true};
constexpr KeyChanged ENTER_DOWN{.key = Key::RETURN, .down = true};
constexpr KeyChanged TAB_DOWN{.key = Key::TAB, .down = true};

// The window's size, and a place on the Game page in it with no button: left
// of the kinds of game and PLAY, under the tab bar.
constexpr int WIDTH = 320;
constexpr int HEIGHT = 200;
constexpr float EMPTY_X = 20.0F;
constexpr float EMPTY_Y = 120.0F;

template <typename T>
T must(std::expected<T, std::string>&& result) {
    if (!result) {
        FAIL(result.error());
    }

    return std::move(result).value();
}

// What the interface draws with.
struct HiddenWindow {
    Video video;
    Window window;
    GpuDevice device;
    Swapchain swapchain;
};

HiddenWindow hidden_window() {
    Video video;
    Window window = must(create_window("wh-app-core-tests", WIDTH, HEIGHT, WindowState::NORMAL, WindowMode::WINDOWED));
    GpuDevice device = must(create_gpu_device());
    Swapchain swapchain = must(create_swapchain(device, window));
    return {.video = std::move(video),
            .window = std::move(window),
            .device = std::move(device),
            .swapchain = std::move(swapchain)};
}

// The menu laid out at 1280 by 720 pixels, one to a dp, in its own fonts,
// where the tab bar's buttons are at these places.
constexpr int WIDE = 1280;
constexpr int TALL = 720;
constexpr float ON_TAB_BAR_Y = 22.0F;
constexpr float ON_GAME_X = 551.0F;
constexpr float ON_REPLAYS_X = 628.0F;
constexpr float ON_SETTINGS_X = 716.0F;
constexpr float ON_QUIT_X = 1253.0F;

void load_fonts(UI& ui) {
    const std::filesystem::path fonts = must(base_folder()) / "fonts";
    for (const char* file : {"Nunito-Bold.ttf", "LilitaOne-Regular.ttf", "JetBrainsMono-Bold.ttf"}) {
        if (const auto loaded = ui.load_font(fonts / file); !loaded) {
            FAIL(loaded.error());
        }
    }
}

// The pixels the page draws in the box of `id` now, line by line.
std::vector<wh::testing::Colour> drawn_box(const HiddenWindow& drawn_on, UI& ui, std::string_view id) {
    ui.update({.width = WIDE, .height = TALL});
    const std::optional<wh::rmlui::PageBox> shown = ui.box("menu", id);
    REQUIRE(shown.has_value());
    const wh::rmlui::PageBox& at = shown.value();
    const wh::testing::Picture drawn = wh::testing::draw_offscreen(
        drawn_on.device, drawn_on.window, WIDE, TALL, {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
        [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
            ui.draw(buffer, frame);
        });
    std::vector<wh::testing::Colour> lines;
    for (int y = at.top; y < at.top + at.height; ++y) {
        for (int x = at.left; x < at.left + at.width; ++x) {
            lines.push_back(drawn.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y)));
        }
    }

    return lines;
}

// The menu screen on the pages in `folder`, after the models the app makes
// for it.
std::expected<MenuScreen, std::string> menu_screen(UI& ui, const std::filesystem::path& folder,
                                                   MenuTab tab = MenuTab::GAME, const Settings& settings = Settings{}) {
    if (const auto added = wh::app::add_settings_model(ui, settings); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_replays_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_sections_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_version_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added =
            wh::app::add_match_setup_model(ui, wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()));
        !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_saved_teams_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_map_editor_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_map_library_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_team_editor_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_scheme_weapons_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_scheme_rules_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_join_game_model(ui); !added) {
        FAIL(added.error());
    }

    // Match setup starts on the made-up Intermediate, as the app's does on
    // the game's.
    wh::app::MatchChoices choices;
    choices.scheme = wh::game::MatchScheme(wh::assets::test::made_builtin_schemes());
    return MenuScreen::create(ui, {.folder = folder, .tab = tab, .choices = choices});
}

// The menu screen on the Welcome page, after the models the app makes for
// it and for the frame.
MenuScreen welcome_screen(UI& ui) {
    if (const auto added = wh::app::add_welcome_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_settings_model(ui, Settings{}); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_sections_model(ui); !added) {
        FAIL(added.error());
    }

    if (const auto added = wh::app::add_version_model(ui); !added) {
        FAIL(added.error());
    }

    return must(MenuScreen::create_welcome(ui, must(base_folder())));
}

// What the Welcome page shows of a folder Steam has, with all of the game.
wh::app::WelcomeShown found_in_steam() {
    return {.folder = std::filesystem::path("C:/Games/Worms Armageddon"),
            .source = wh::app::FolderSource::STEAM,
            .check = {.program = true, .graphics = true, .schemes = {}, .recordings = 214}};
}

// `count` recordings for the Replays page, "Game 0" first.
std::vector<ReplayEntry> recordings(std::size_t count) {
    std::vector<ReplayEntry> entries;
    entries.reserve(count);
    for (std::size_t entry = 0; entry < count; ++entry) {
        entries.push_back({.file = std::format("{}.WAgame", entry),
                           .date = "2026-07-03 22:34",
                           .kind = "Offline",
                           .title = std::format("Game {}", entry)});
    }

    return entries;
}

// The Settings sections at 1280 by 720: the title line, and the Controls
// section's name on it, the last.
constexpr float ON_TITLE_LINE_Y = 68.0F;
constexpr float ON_CONTROLS_SECTION_X = 1190.0F;
// The Sound section's second row, and on it, in a window as small as 640 by
// 480, its setting's name and its slider.
constexpr float ON_SECOND_SETTING_Y = 214.0F;
constexpr float ON_SETTING_NAME_X = 120.0F;
constexpr float ON_NARROW_SLIDER_X = 230.0F;
constexpr float OFF_THE_WINDOW_X = 10.0F;

// The Replays page at 1280 by 720: a place on its first row, and one on the
// last row that shows of a list longer than the page.
constexpr float ON_ROWS_X = 640.0F;
constexpr float ON_FIRST_ROW_Y = 163.0F;
constexpr float ON_LAST_ROW_Y = 620.0F;
// The card beside the list: its PLAY REPLAY button.
constexpr float ON_CARD_PLAY_X = 1000.0F;
constexpr float ON_CARD_PLAY_Y = 600.0F;
// More recordings than the page shows at once.
constexpr std::size_t MANY = 60;
// A map picture's bytes, and a blue's.
constexpr std::size_t MAP_BYTES =
    static_cast<std::size_t>(wh::game::MAP_PICTURE_WIDTH) * static_cast<std::size_t>(wh::game::MAP_PICTURE_HEIGHT) * 4U;
constexpr std::uint8_t BLUE_BYTE = 0x80;

// Match setup at 1280 by 720: the turn time's row, and on its stepper the
// arrows and the value between them.
constexpr float ON_TURN_TIME_Y = 229.0F;
// On Add a team's third saved team's row, under Create a new team, right
// of its title line, and on its footer's Edit team.
constexpr float ON_THIRD_SAVED_Y = 314.0F;
constexpr float OFF_THE_ROWS_X = 1000.0F;
constexpr float ON_EDIT_TEAM_X = 1040.0F;
constexpr float ON_FOOT_Y = 700.0F;
constexpr float ON_LEFT_ARROW_X = 625.0F;
constexpr float ON_RIGHT_ARROW_X = 790.0F;
constexpr float ON_STEP_VALUE_X = 707.0F;
// The Map window's New random map.
constexpr float ON_NEW_MAP_X = 200.0F;
constexpr float ON_NEW_MAP_Y = 340.0F;

// Off the Welcome page's window and controls, above its title.
constexpr float OFF_THE_WELCOME_X = 640.0F;
constexpr float OFF_THE_WELCOME_Y = 120.0F;

// A click at (x, y) after the pointer moves there: the actions it asked for.
std::vector<std::string> click(UI& ui, float x, float y) {
    CHECK(ui.apply(PointerMoved{.x = x, .y = y}));
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = x, .y = y}));
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = x, .y = y}));
    return ui.take_actions();
}

// The Replays card tells about the row of `entries` the focus lit, as the
// app has it do, with `facts` as its file's.
void follow_lit_row(UI& ui, std::span<const ReplayEntry> entries,
                    const std::optional<wh::game::ReplayFacts>& facts = std::nullopt) {
    for (const wh::rmlui::ShownText& shown : ui.take_shown()) {
        const auto row = wh::app::replay_chosen(shown.text);
        if (shown.model == wh::app::REPLAYS_MODEL && shown.name == "lit" && row) {
            wh::app::show_replay_card(ui, entries, *row, facts);
        }
    }
}

// The interface on `drawn_on`, in the menu's own fonts.
UI fonted_ui(const HiddenWindow& drawn_on) {
    UI made = must(UI::create(drawn_on.device, drawn_on.swapchain));
    load_fonts(made);
    return made;
}

// The Settings sections on one interface, the window on the middle of three
// screens and SDL on the first of two GPU drivers: what keys from a section
// as it opens ask for, and Enter after them, or Right where they and Enter
// ask for nothing. Enter presses a button, Left and Right move a slider, at
// half, a step, and step a stepper but at its end. Up from a section's
// first control is the Settings tab, and Down from it the control again,
// and Down from its last stays there; none reaches Quit.
struct SettingsArrows {
    using Asked = std::vector<std::string>;

    // Each of `cases` from `section` as it opens: its keys, and what they ask for.
    static void check(std::string_view section, std::initializer_list<std::pair<std::vector<Key>, Asked>> cases) {
        SettingsArrows arrows;
        std::size_t index = 0;
        for (const auto& [keys, asked] : cases) {
            CAPTURE(section, index, asked);
            CHECK(arrows.asked(section, keys) == asked);
            ++index;
        }
    }

    SettingsArrows() {
        const std::vector<std::string> screens{"LEFT", "MIDDLE", "RIGHT"};
        wh::app::show_screens(ui, screens, "MIDDLE");
        const std::vector<std::string> drivers{"vulkan", "direct3d12"};
        wh::app::show_renderers(ui, drivers, "vulkan", {});
    }

    Asked asked(std::string_view section, const std::vector<Key>& keys) {
        // Another section first, so this one opens afresh.
        const std::string_view other = section == "section:general" ? "section:sound" : "section:general";
        CHECK(screen.apply_action(other, ui) == ScreenRequest::NONE);
        CHECK(screen.apply_action(section, ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
        for (const Key key : keys) {
            CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
            CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        }

        CHECK(ui.apply(ENTER_DOWN));
        Asked actions = ui.take_actions();
        const bool right = actions.empty();
        if (right) {
            CHECK(ui.apply(KeyChanged{.key = Key::RIGHT, .down = true}));
            actions = ui.take_actions();
        }

        // Let go for the next case, which asks for nothing more.
        static_cast<void>(ui.apply(KeyChanged{.key = Key::RETURN, .down = false}));
        if (right) {
            static_cast<void>(ui.apply(KeyChanged{.key = Key::RIGHT, .down = false}));
        }

        CHECK(ui.take_actions().empty());
        return actions;
    }

    HiddenWindow window = hidden_window();
    UI ui = fonted_ui(window);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
};

// A picture of `header`'s map in `colours` colours, as a .PNG loads.
wh::assets::MapPicture colour_picture(const wh::assets::MapHeader& header, std::uint16_t colours) {
    wh::assets::MapPicture picture;
    picture.header = header;
    picture.width = 640;
    picture.height = 32;
    picture.palette_count = colours;
    picture.pixels.assign(std::size_t{picture.width} * picture.height, 1);
    return picture;
}

}  // namespace

TEST_CASE("the menu screen shows the Game page on the menu layer", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    // With no page shown, a key goes on to the game.
    CHECK_FALSE(ui.apply(KEY_A_DOWN));

    REQUIRE(menu_screen(ui, must(base_folder())).has_value());
    // A page on the menu layer takes every press.
    CHECK(ui.apply(KEY_A_DOWN));
}

TEST_CASE("a menu screen without its Game page is an error", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    const TempFolder empty("wh-app-core-tests");
    CHECK_FALSE(menu_screen(ui, empty.root()).has_value());
    CHECK_FALSE(ui.apply(KEY_A_DOWN));
}

TEST_CASE("a page's action names what the menu does, and any other name does nothing", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("quit", ui) == ScreenRequest::QUIT);
    CHECK(screen.apply_action("play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::GAME);
}

TEST_CASE("a tab's action opens its page with the focus on its first button, or on its tab when it has none", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    // Enter presses what has the focus: the Local Game row on the Game
    // page, which asks for Match setup.
    const auto [tab, page, pressed] = GENERATE(
        std::tuple("tab:replays", MenuPage::REPLAYS, std::vector<std::string>{"tab:replays"}),
        std::tuple("tab:settings", MenuPage::SETTINGS_GENERAL, std::vector<std::string>{"settings:game-folder"}),
        std::tuple("tab:game", MenuPage::GAME, std::vector<std::string>{"game:play"}));
    CAPTURE(tab);
    CHECK(screen.apply_action(tab, ui) == ScreenRequest::NONE);
    CHECK(screen.page() == page);
    ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == pressed);
}

TEST_CASE("the Settings sections' controls ask for the folder dialog, either way of the window and each volume",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const auto press = [&ui, &screen] {
        CHECK(ui.apply(ENTER_DOWN));
        const std::vector<std::string> actions = ui.take_actions();
        REQUIRE(actions.size() == 1);
        return screen.apply_action(actions.front(), ui);
    };

    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(press() == ScreenRequest::CHOOSE_GAME_FOLDER);

    CHECK(screen.apply_action("section:display", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    // The window's stepper, as the model has the window: Enter and the
    // step to the other end ask for that end, and the step past its own
    // for nothing.
    const auto step = [&ui, &screen](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        const std::vector<std::string> actions = ui.take_actions();
        return actions.empty() ? ScreenRequest::NONE : screen.apply_action(actions.front(), ui);
    };
    CHECK(press() == ScreenRequest::ENTER_FULLSCREEN);
    CHECK(step(Key::RIGHT) == ScreenRequest::ENTER_FULLSCREEN);
    CHECK(step(Key::LEFT) == ScreenRequest::NONE);
    Settings fullscreen;
    fullscreen.window.fullscreen = true;
    wh::app::show_settings(ui, fullscreen);
    ui.refresh();
    CHECK(press() == ScreenRequest::LEAVE_FULLSCREEN);
    CHECK(step(Key::LEFT) == ScreenRequest::LEAVE_FULLSCREEN);
    CHECK(step(Key::RIGHT) == ScreenRequest::NONE);

    // The sound's sliders, in their order, the first lit as the section
    // opens: Enter presses nothing on them, and Right moves each a step from
    // where it starts. The app answers that, not the screen.
    CHECK(screen.apply_action("section:sound", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    for (const Volume which : Settings::Sound::VOLUMES) {
        CAPTURE(Settings::Sound::name(which));
        CHECK(ui.apply(ENTER_DOWN));
        CHECK(ui.take_actions().empty());
        CHECK(ui.apply(KeyChanged{.key = Key::RIGHT, .down = true}));
        const std::string moved = std::format("settings:sound:{}:{}", Settings::Sound::name(which),
                                              Settings{}.sound.volume(which) + Settings::Sound::VOLUME_STEP);
        CHECK(ui.take_actions() == std::vector{moved});
        CHECK(screen.apply_action(moved, ui) == ScreenRequest::NONE);
        CHECK(ui.apply(TAB_DOWN));
    }

    // None of them leaves the section.
    CHECK(screen.page() == MenuPage::SETTINGS_SOUND);
}

TEST_CASE("in Settings > General the arrows move between its controls, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The game folder's button.
    SettingsArrows::check("section:general", {{{}, {"settings:game-folder"}},
                                              {{Key::RIGHT}, {"settings:game-folder"}},
                                              {{Key::UP}, {"tab:settings"}},
                                              {{Key::UP, Key::DOWN}, {"settings:game-folder"}}});
}

TEST_CASE("in Settings > Display the arrows move between its controls, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The window, windowed, steps to fullscreen only, which Enter asks for too;
    // V-sync, on, to off only; the screen, the middle one, to either side, as
    // Enter asks for the next; the renderer, SDL on the first driver, as the
    // screen; the loading screen, modern, to classic only.
    SettingsArrows::check(
        "section:display",
        {{{}, {"settings:window:fullscreen"}},
         {{Key::LEFT}, {"settings:window:fullscreen"}},
         {{Key::RIGHT}, {"settings:window:fullscreen", "settings:window:fullscreen"}},
         {{Key::UP}, {"tab:settings"}},
         {{Key::RIGHT, Key::UP}, {"settings:window:fullscreen", "tab:settings"}},
         {{Key::UP, Key::DOWN}, {"settings:window:fullscreen"}},
         {{Key::DOWN, Key::DOWN}, {"settings:vsync:off"}},
         {{Key::DOWN, Key::DOWN, Key::RIGHT}, {"settings:vsync:off"}},
         {{Key::DOWN, Key::DOWN, Key::LEFT}, {"settings:vsync:off", "settings:vsync:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:screen:RIGHT"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT}, {"settings:screen:LEFT", "settings:screen:RIGHT"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::RIGHT}, {"settings:screen:RIGHT", "settings:screen:RIGHT"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::UP}, {"settings:vsync:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:renderer:direct3d12"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:renderer:cpu", "settings:renderer:direct3d12"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::RIGHT},
          {"settings:renderer:direct3d12", "settings:renderer:direct3d12"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:modern-loading:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT}, {"settings:modern-loading:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::RIGHT},
          {"settings:modern-loading:off", "settings:modern-loading:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:modern-loading:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::UP}, {"settings:renderer:direct3d12"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::UP}, {"settings:screen:RIGHT"}},
         {{Key::DOWN, Key::DOWN, Key::UP}, {"settings:ui-scale:1x"}}});
}

TEST_CASE("in Settings > Match the arrows move between its controls, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The detail level, at the most, steps down only, as Enter goes round to
    // none; the tags, off, to on only; the replay info, the drop shadow, the
    // lighting, the particles and the bloom, on, to off only; the effects,
    // ALL by default, at either end of its cycle.
    SettingsArrows::check(
        "section:match",
        {{{}, {"settings:match:detail:0"}},
         {{Key::LEFT}, {"settings:match:detail:4", "settings:match:detail:0"}},
         {{Key::RIGHT}, {"settings:match:detail:0"}},
         {{Key::UP}, {"tab:settings"}},
         {{Key::UP, Key::DOWN}, {"settings:match:detail:0"}},
         {{Key::DOWN}, {"settings:match:see-through-tags:on"}},
         {{Key::DOWN, Key::LEFT}, {"settings:match:see-through-tags:on"}},
         {{Key::DOWN, Key::RIGHT}, {"settings:match:see-through-tags:on", "settings:match:see-through-tags:on"}},
         {{Key::DOWN, Key::DOWN}, {"settings:match:replay-info:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:match:drop-shadow:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:match:drop-shadow:off", "settings:match:drop-shadow:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:match:effects:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:match:effects:off", "settings:match:effects:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:match:lighting:high"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:match:lighting:off", "settings:match:lighting:high"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::RIGHT},
          {"settings:match:lighting:high", "settings:match:lighting:high"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:match:particles:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:match:particles:off", "settings:match:particles:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:match:bloom:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT},
          {"settings:match:bloom:off", "settings:match:bloom:off"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN},
          {"settings:match:bloom:off"}},
         {{Key::DOWN, Key::DOWN, Key::UP}, {"settings:match:see-through-tags:on"}}});
}

TEST_CASE("in Settings > Match on a 640 by 480 window the list scrolls to keep the focused control in view", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int SMALL_WIDE = 640;
    constexpr int SMALL_TALL = 480;
    const auto note_for = [](std::string_view row) -> std::string_view {
        if (row == "drop-shadow") {
            return "drop-shadow-cpu";
        }

        if (row == "effects") {
            return "effects-cpu";
        }

        if (row == "lighting") {
            return "lighting-cpu";
        }

        if (row == "particles") {
            return "particles-cpu";
        }

        if (row == "bloom") {
            return "bloom-cpu";
        }

        return {};
    };
    const auto check_page = [&](const Settings& settings, bool cpu_draws) {
        CAPTURE(cpu_draws);
        const HiddenWindow window = hidden_window();
        UI ui = fonted_ui(window);
        const CapturedLogs logs;
        MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::GAME, settings));
        CHECK(screen.apply_action("section:match", ui) == ScreenRequest::NONE);
        const auto update = [&ui] { ui.update({.width = SMALL_WIDE, .height = SMALL_TALL}); };
        update();
        const std::optional<wh::rmlui::PageBox> list = ui.box("menu", "match-settings");
        REQUIRE(list.has_value());
        const wh::rmlui::PageBox& list_box = list.value();
        const auto in_view = [&ui, &list_box](std::string_view id) {
            const std::optional<wh::rmlui::PageBox> box = ui.box("menu", id);
            return box && box->top >= list_box.top && box->top + box->height <= list_box.top + list_box.height;
        };
        const auto check_note = [&](std::string_view row) {
            const std::string_view note_id = note_for(row);
            if (note_id.empty()) {
                return;
            }

            CAPTURE(row, note_id, cpu_draws);
            const std::optional<wh::rmlui::PageBox> note = ui.box("menu", note_id);
            const std::optional<wh::rmlui::PageBox> control = ui.box("menu", row);
            if (cpu_draws) {
                REQUIRE(note.has_value());
                REQUIRE(control.has_value());
                const wh::rmlui::PageBox& note_box = note.value();
                const wh::rmlui::PageBox& control_box = control.value();
                CHECK(shown_words(ui, "menu", note_id) == "Needs an SDL renderer");
                CHECK(note_box.width > 0);
                CHECK(note_box.height > 0);
                CHECK(note_box.top >= list_box.top);
                CHECK(note_box.top + note_box.height <= list_box.top + list_box.height);
                CHECK(note_box.left + note_box.width <= control_box.left);
            } else {
                CHECK_FALSE(note.has_value());
            }
        };

        // The last row, Bloom, starts below the well's first view.
        CHECK(MenuScreen::focused(ui) == "detail");
        CHECK(in_view("detail"));
        CHECK_FALSE(in_view("bloom"));

        const std::array<const char*, 7> rows{"see-through-tags", "replay-info", "drop-shadow", "effects",
                                              "lighting",         "particles",   "bloom"};
        for (const char* row : rows) {
            CAPTURE(row, "keyboard");
            CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
            CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = false}));
            update();
            CHECK(MenuScreen::focused(ui) == row);
            CHECK(in_view(row));
            check_note(row);
        }

        REQUIRE(MenuScreen::focus(ui, "detail"));
        update();
        for (const char* row : rows) {
            CAPTURE(row, "gamepad");
            CHECK(ui.apply(ActionChanged{.action = UIAction::DOWN, .down = true}));
            CHECK(ui.apply(ActionChanged{.action = UIAction::DOWN, .down = false}));
            update();
            CHECK(MenuScreen::focused(ui) == row);
            CHECK(in_view(row));
            check_note(row);
        }

        CHECK(ui.apply(ActionChanged{.action = UIAction::UP, .down = true}));
        CHECK(ui.apply(ActionChanged{.action = UIAction::UP, .down = false}));
        update();
        CHECK(MenuScreen::focused(ui) == "particles");
        CHECK(in_view("particles"));

        // The Lighting explanation fits inside the fixed-height about card
        // without scrolling.
        REQUIRE(MenuScreen::focus(ui, "lighting"));
        update();
        const std::optional<wh::rmlui::PageBox> card = ui.box("menu", "match-about");
        const std::optional<wh::rmlui::PageBox> text = ui.box("menu", "lighting-about");
        REQUIRE(card.has_value());
        REQUIRE(text.has_value());
        const wh::rmlui::PageBox& card_box = card.value();
        const wh::rmlui::PageBox& text_box = text.value();
        CAPTURE(card_box.top, card_box.height, text_box.top, text_box.height);
        CHECK(text_box.top >= card_box.top);
        CHECK(text_box.top + text_box.height <= card_box.top + card_box.height);
        CHECK(logs.warnings().empty());
    };

    check_page(Settings{}, false);
    Settings cpu;
    cpu.window.backend = wh::game::DrawBackend::CPU;
    check_page(cpu, true);
}

TEST_CASE("in Settings > Sound the arrows move between its controls, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The sliders, and the sound in the background, off, which steps to on
    // only.
    SettingsArrows::check(
        "section:sound",
        {{{}, {"settings:sound:ui_audio:55"}},
         {{Key::DOWN}, {"settings:sound:ui_music:55"}},
         {{Key::DOWN, Key::DOWN}, {"settings:sound:game_volume:55"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:sound:game_music:80"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:sound-in-background:on"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, {"settings:sound-in-background:on"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::RIGHT},
          {"settings:sound-in-background:on", "settings:sound-in-background:on"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::LEFT}, {"settings:sound-in-background:on"}},
         {{Key::LEFT}, {"settings:sound:ui_audio:45"}},
         {{Key::DOWN, Key::LEFT}, {"settings:sound:ui_music:45"}},
         {{Key::RIGHT, Key::RIGHT}, {"settings:sound:ui_audio:55", "settings:sound:ui_audio:60"}},
         {{Key::UP}, {"tab:settings"}},
         {{Key::UP, Key::DOWN}, {"settings:sound:ui_audio:55"}},
         {{Key::DOWN, Key::UP}, {"settings:sound:ui_audio:55"}},
         {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::UP}, {"settings:sound:game_music:80"}}});
}

TEST_CASE("in Settings > Controls the arrows move between its rows, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The open weapon panel's first row is the 20th; the keys of the fuse,
    // the bounce and the view, which no key changes, are passed over.
    constexpr std::size_t DOWNS_TO_PANEL = 16;
    const std::vector<Key> to_panel(DOWNS_TO_PANEL, Key::DOWN);
    std::vector<Key> to_panel_pad = to_panel;
    to_panel_pad.push_back(Key::RIGHT);
    // The screen's first row is the 26th, after the panel's six.
    constexpr std::size_t PANEL_ROWS = 6;
    std::vector<Key> to_screen = to_panel;
    to_screen.insert(to_screen.end(), PANEL_ROWS, Key::DOWN);
    std::vector<Key> to_screen_pad = to_screen;
    to_screen_pad.push_back(Key::RIGHT);

    // A row's keys and, right of them, its buttons.
    SettingsArrows::check("section:controls", {{{}, {"settings:controls:0:keys"}},
                                               {{Key::RIGHT}, {"settings:controls:0:pad"}},
                                               {{Key::DOWN}, {"settings:controls:1:keys"}},
                                               {{Key::UP}, {"tab:settings"}},
                                               {{Key::UP, Key::DOWN}, {"settings:controls:0:keys"}},
                                               // Down past the match's rows, the panel's own keys and buttons.
                                               {to_panel, {"settings:controls:19:keys"}},
                                               {to_panel_pad, {"settings:controls:19:pad"}},
                                               // Down past the panel's, the screen's.
                                               {to_screen, {"settings:controls:25:keys"}},
                                               {to_screen_pad, {"settings:controls:25:pad"}}});
}

TEST_CASE("the Controls card says what the row asking takes: a key, a button, or for the view's row a stick", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The rows' Fire, the view's, and the screen's Detail level.
    constexpr std::size_t FIRE = 6;
    constexpr std::size_t MOVE_VIEW = 18;
    constexpr std::size_t DETAIL_LEVEL = 25;

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(screen.apply_action("section:controls", ui) == ScreenRequest::NONE);
    // Which of the key's, the button's and the stick's lines show.
    const auto shown = [&ui](std::size_t row, wh::app::ControlDevice device) {
        wh::app::show_controls(ui, wh::controls::default_bindings(),
                               wh::app::ControlAsked{.row = row, .device = device});
        ui.update({.width = WIDE, .height = TALL});
        return std::array{
            ui.box("menu", "controls-about-key").has_value(), ui.box("menu", "controls-about-held-key").has_value(),
            ui.box("menu", "controls-about-button").has_value(), ui.box("menu", "controls-about-stick").has_value()};
    };

    CHECK(shown(FIRE, wh::app::ControlDevice::KEYBOARD) == std::array{true, false, false, false});
    CHECK(shown(DETAIL_LEVEL, wh::app::ControlDevice::KEYBOARD) == std::array{false, true, false, false});
    CHECK(shown(FIRE, wh::app::ControlDevice::GAMEPAD) == std::array{false, false, true, false});
    CHECK(shown(DETAIL_LEVEL, wh::app::ControlDevice::GAMEPAD) == std::array{false, false, true, false});
    CHECK(shown(MOVE_VIEW, wh::app::ControlDevice::GAMEPAD) == std::array{false, false, false, true});

    // Each line names its ways out, the row's own control among them.
    std::ifstream file(must(base_folder()) / "pages" / "settings-controls.rml");
    REQUIRE(file);
    std::map<std::string, std::string> lines;
    for (std::string line; std::getline(file, line);) {
        for (const char* id :
             {"controls-about-key", "controls-about-held-key", "controls-about-button", "controls-about-stick"}) {
            if (line.find(std::format("id=\"{}\"", id)) != std::string::npos) {
                lines[id] = line;
            }
        }
    }

    CHECK(lines["controls-about-key"].find("Escape, a left click or its own key") != std::string::npos);
    CHECK(lines["controls-about-held-key"].find("Escape, a left click or its own key") != std::string::npos);
    CHECK(lines["controls-about-held-key"].find("with Shift, Ctrl or Alt held") != std::string::npos);
    CHECK(lines["controls-about-button"].find("Its own button, Escape or a click") != std::string::npos);
    CHECK(lines["controls-about-stick"].find("Its own stick, Escape or a click") != std::string::npos);
}

TEST_CASE("a second menu screen on the same interface shows its pages too", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen first = must(menu_screen(ui, must(base_folder())));
    CHECK(first.apply_action("tab:settings", ui) == ScreenRequest::NONE);

    // As when the app comes back to the menu: the settings model is the
    // app's, made once.
    MenuScreen second = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(second.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    CHECK(second.page() == MenuPage::SETTINGS_GENERAL);
}

TEST_CASE("each Settings section reads every value it names from the settings", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::array<std::string_view, 5> SECTIONS{"section:general", "section:display", "section:match",
                                                       "section:sound", "section:controls"};

    // One interface for every section, each shown with the settings as they
    // start.
    const HiddenWindow window = hidden_window();
    UI ui = fonted_ui(window);
    const CapturedLogs logs;
    Settings settings;
    must(wh::app::add_settings_model(ui, settings));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    // For the Game page the menu opens on.
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    for (const std::string_view section : SECTIONS) {
        CAPTURE(section);
        settings = Settings{};
        wh::app::show_settings(ui, settings);
        CHECK(screen.apply_action(section, ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});

        // The values change, and the page lays out again with them.
        settings.game.folder = must(base_folder());
        settings.window.fullscreen = true;
        settings.sound = {.ui_audio = 0, .ui_music = 0, .game_volume = 0};
        settings.match = {.detail = 0, .see_through_tags = true, .replay_info = false};
        wh::app::show_settings(ui, settings);
        ui.update({.width = WIDE, .height = TALL});
        // Down the section's controls, each setting the card's `about` as
        // it's lit.
        for (int control = 0; control < 7; ++control) {
            CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
            static_cast<void>(ui.apply(KeyChanged{.key = Key::DOWN, .down = false}));
            ui.update({.width = WIDE, .height = TALL});
        }

        // RmlUi warns of a name a page reads that its model doesn't have,
        // and the interface of a focus-shows that sets nothing.
        CHECK(logs.warnings().empty());
    }
}

TEST_CASE("the General section shows the WormNET name under the name only where it isn't the name typed", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    Settings settings;
    settings.player.name = "Piotr";
    must(wh::app::add_settings_model(ui, settings));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(screen.apply_action("section:general", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "wormnet-name"));

    // A space and a letter WormNET has no place for.
    settings.player.name = "Piotr \xC5\xBB";
    wh::app::show_settings(ui, settings);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "wormnet-name"));

    settings.player.name = "Piotr";
    wh::app::show_settings(ui, settings);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "wormnet-name"));
}

TEST_CASE("every menu page names this build's version under the wordmark", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    const std::string version = wh::app::version_text(wh::app::build_version());
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shown_words(ui, "menu", "build-version") == version);

    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shown_words(ui, "menu", "build-version") == version);
}

TEST_CASE("the menu shows the update notice only when a newer release exists", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "update-notice"));

    // The bar keeps "Update" and the release on one line, with a space that
    // doesn't break.
    wh::app::show_update(ui, "0.3.0");
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "update-notice"));
    CHECK(shown_words(ui, "menu", "update-notice") == "Update&nbsp;0.3.0 available");

    // The General section's Updates row shows the same notice.
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "update-notice"));
    CHECK(ui.box("menu", "settings-update-notice"));
    CHECK(shown_words(ui, "menu", "settings-update-notice") == "Update 0.3.0 available");
}

TEST_CASE("in a small window the tabs keep their words whole, and the update notice gives way", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int SMALL_WIDE = 640;
    constexpr int SMALL_TALL = 480;
    constexpr int MIDDLE_WIDE = 800;
    constexpr int MIDDLE_TALL = 600;
    static constexpr std::string_view RELEASE_BUILD = "0.2.0 (1a2b3c4d5e6f)";
    static constexpr std::string_view DEV_BUILD = "0.2.0 (1a2b3c4d5e6f-modified)";
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));

    const auto shown_box = [&ui](std::string_view id) {
        const std::optional<wh::rmlui::PageBox> shown = ui.box("menu", id);
        REQUIRE(shown.has_value());
        return shown.value();
    };
    const auto build_is = [&ui](std::string_view version) {
        must(ui.set_value(wh::app::VERSION_MODEL, "version", std::string(version)));
    };

    // The tabs and their hints from left to right, each as wide as a wide
    // window has it, and the whole notice as wide as it is there.
    static constexpr std::array<std::string_view, 5> ACROSS{"prev-tab-hint", "tab-game", "tab-replays", "tab-settings",
                                                            "next-tab-hint"};
    build_is(RELEASE_BUILD);
    wh::app::show_update(ui, "0.3.0");
    ui.update({.width = WIDE, .height = TALL});
    std::array<int, ACROSS.size()> whole{};
    for (std::size_t at = 0; at < ACROSS.size(); ++at) {
        whole.at(at) = shown_box(ACROSS.at(at)).width;
        CHECK(whole.at(at) > 0);
    }
    const int whole_notice = shown_box("update-notice").width;

    // In a window of this size the bar keeps the version, each tab and each
    // hint whole and apart, and Quit's button inside the window.
    const auto bar_reads = [&ui, &shown_box, &whole](int width, int height) {
        constexpr int QUIT_BUTTON = 28;
        CAPTURE(width);
        ui.update({.width = width, .height = height});
        const wh::rmlui::PageBox version = shown_box("build-version");
        const wh::rmlui::PageBox tabs = shown_box("tabs");
        const wh::rmlui::PageBox quit = shown_box("quit-place");
        CHECK(tabs.left >= version.left + version.width);
        CHECK(tabs.left + tabs.width <= quit.left);
        CHECK(quit.width >= QUIT_BUTTON);
        CHECK(quit.left + quit.width <= width);
        int reached = tabs.left;
        for (std::size_t at = 0; at < ACROSS.size(); ++at) {
            CAPTURE(ACROSS.at(at));
            const wh::rmlui::PageBox box = shown_box(ACROSS.at(at));
            CHECK(box.width == whole.at(at));
            CHECK(box.left >= reached);
            reached = box.left + box.width;
        }

        CHECK(reached <= tabs.left + tabs.width);
    };
    // How wide the part of the notice on the bar's line is: none of it once
    // it starts on the line under, which the bar doesn't show.
    const auto notice_on_the_line = [&shown_box] {
        const wh::rmlui::PageBox place = shown_box("update-place");
        const wh::rmlui::PageBox notice = shown_box("update-notice");
        CHECK(notice.left >= place.left);
        return notice.top < place.top + place.height ? notice.width : 0;
    };
    // The pixels in the notice's colour the bar draws in the notice's place.
    const auto notice_pixels = [&window, &ui, &shown_box](int width, int height) {
        constexpr std::uint8_t MUCH_RED = 0xC0;
        constexpr std::uint8_t LITTLE_BLUE = 0x80;
        ui.update({.width = width, .height = height});
        const wh::rmlui::PageBox place = shown_box("update-place");
        const wh::testing::Picture drawn = wh::testing::draw_offscreen(
            window.device, window.window, static_cast<std::uint32_t>(width), static_cast<std::uint32_t>(height),
            {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
            [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
                ui.draw(buffer, frame);
            });
        std::size_t pixels = 0;
        for (int y = place.top; y < place.top + place.height; ++y) {
            for (int x = place.left; x < place.left + place.width; ++x) {
                const wh::testing::Colour colour =
                    drawn.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y));
                pixels += colour[0] >= MUCH_RED && colour[2] < LITTLE_BLUE ? 1U : 0U;
            }
        }

        return pixels;
    };

    // Without a notice, a dev build's long version widens the corner and the
    // tabs move over.
    must(ui.set_value(wh::app::VERSION_MODEL, wh::app::UPDATE_AVAILABLE_VALUE, false));
    build_is("0.2.0");
    bar_reads(SMALL_WIDE, SMALL_TALL);
    const wh::rmlui::PageBox number_only = shown_box("build-version");
    build_is(DEV_BUILD);
    bar_reads(SMALL_WIDE, SMALL_TALL);
    CHECK(shown_box("build-version").width > number_only.width);
    build_is(RELEASE_BUILD);
    bar_reads(SMALL_WIDE, SMALL_TALL);

    // Beside a release build's version the small window has room for
    // "Update 0.3.0" and not for "available".
    wh::app::show_update(ui, "0.3.0");
    bar_reads(SMALL_WIDE, SMALL_TALL);
    const int release_only = notice_on_the_line();
    CHECK(release_only > 0);
    CHECK(release_only < whole_notice);
    CHECK(notice_pixels(SMALL_WIDE, SMALL_TALL) > 0);

    // Beside a dev build's version it has room for none of it, and draws
    // none of it.
    build_is(DEV_BUILD);
    bar_reads(SMALL_WIDE, SMALL_TALL);
    CHECK(notice_on_the_line() == 0);
    CHECK(notice_pixels(SMALL_WIDE, SMALL_TALL) == 0);

    // At 800 by 600 the bar shows the whole notice beside either version.
    for (const std::string_view build : {RELEASE_BUILD, DEV_BUILD}) {
        CAPTURE(build);
        build_is(build);
        bar_reads(MIDDLE_WIDE, MIDDLE_TALL);
        CHECK(notice_on_the_line() == whole_notice);
    }

    // The longest release the notice names, and one it has to shorten, leave
    // the bar whole in either window.
    for (const std::string_view latest : {"999.999.999", "123456789012345678901234567890.1.2"}) {
        CAPTURE(latest);
        wh::app::show_update(ui, std::string(latest));
        for (const std::string_view build : {RELEASE_BUILD, DEV_BUILD}) {
            build_is(build);
            bar_reads(SMALL_WIDE, SMALL_TALL);
            bar_reads(MIDDLE_WIDE, MIDDLE_TALL);
        }
    }

    CHECK(shown_words(ui, "menu", "update-notice") == "Update&nbsp;12345678... available");

    // Quit still takes the focus and asks to quit.
    ui.update({.width = SMALL_WIDE, .height = SMALL_TALL});
    constexpr float BLANK_X = 6.0F;
    constexpr float BLANK_Y = 6.0F;
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = BLANK_X, .y = BLANK_Y}));
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = BLANK_X, .y = BLANK_Y}));
    CHECK(ui.apply(UP_DOWN));
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"quit"});
}

TEST_CASE("in a wide window the tabs stay where they are when the update notice appears", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));

    // Where each tab and each hint starts, from left to right.
    static constexpr std::array<std::string_view, 5> ACROSS{"prev-tab-hint", "tab-game", "tab-replays", "tab-settings",
                                                            "next-tab-hint"};
    const auto starts = [&ui] {
        ui.update({.width = WIDE, .height = TALL});
        std::array<int, ACROSS.size()> lefts{};
        for (std::size_t at = 0; at < ACROSS.size(); ++at) {
            const std::optional<wh::rmlui::PageBox> shown = ui.box("menu", ACROSS.at(at));
            REQUIRE(shown.has_value());
            lefts.at(at) = shown.value().left;
        }

        return lefts;
    };

    // Beside a release build's version the tabs sit in the middle of the
    // bar: as far from its left end as from its right.
    must(ui.set_value(wh::app::VERSION_MODEL, "version", std::string("0.2.0 (1a2b3c4d5e6f)")));
    const std::array<int, ACROSS.size()> in_the_middle = starts();
    const std::optional<wh::rmlui::PageBox> last = ui.box("menu", ACROSS.back());
    REQUIRE(last.has_value());
    const int left_of_them = in_the_middle.front();
    const int right_of_them = WIDE - (last.value().left + last.value().width);
    CHECK(std::max(left_of_them, right_of_them) - std::min(left_of_them, right_of_them) <= 1);

    // The notice takes its place beside the version, and no tab moves.
    wh::app::show_update(ui, "0.3.0");
    CHECK(starts() == in_the_middle);
    CHECK(ui.box("menu", "update-notice"));
    must(ui.set_value(wh::app::VERSION_MODEL, wh::app::UPDATE_AVAILABLE_VALUE, false));
    CHECK(starts() == in_the_middle);

    // Beside a dev build's long version the tabs start further right, and
    // the notice leaves them there too.
    must(ui.set_value(wh::app::VERSION_MODEL, "version", std::string("0.2.0 (1a2b3c4d5e6f-modified)")));
    const std::array<int, ACROSS.size()> moved_over = starts();
    CHECK(moved_over.front() > in_the_middle.front());
    wh::app::show_update(ui, "0.3.0");
    CHECK(starts() == moved_over);
}

TEST_CASE("the General section's Reset all settings says when it asks to be pressed again, and when it's done",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    must(wh::app::add_settings_model(ui, Settings{}));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(screen.apply_action("section:general", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "reset-asked"));
    CHECK_FALSE(ui.box("menu", "reset-done"));

    using wh::app::ResetStep;
    wh::app::show_reset_step(ui, ResetStep::ASKED);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "reset-asked"));
    CHECK_FALSE(ui.box("menu", "reset-done"));

    wh::app::show_reset_step(ui, ResetStep::DONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "reset-asked"));
    CHECK(ui.box("menu", "reset-done"));
}

TEST_CASE("Page Up and Page Down and the shoulders go through the tabs, a tab a press", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));

    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.page() == MenuPage::REPLAYS);
    // Held down, the key repeats, and the tab stays.
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true, .repeat = true}, ui));
    CHECK(screen.page() == MenuPage::REPLAYS);
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = false}, ui));
    CHECK(screen.page() == MenuPage::REPLAYS);

    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = false}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    // Past the last tab is the first.
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);

    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_TAB, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_UP, .down = true}, ui));
    CHECK(screen.page() == MenuPage::REPLAYS);
}

TEST_CASE("Q and E and the triggers keep a tab with one section on its page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const auto [tab, page] =
        GENERATE(std::pair("tab:game", MenuPage::GAME), std::pair("tab:replays", MenuPage::REPLAYS));
    CAPTURE(tab);
    CHECK(screen.apply_action(tab, ui) == ScreenRequest::NONE);

    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_SECTION, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}, ui));
    CHECK(screen.apply_action("section:next", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("section:previous", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == page);
    // Staying on the page is no click.
    CHECK(screen.take_sounds().empty());
}

TEST_CASE("Q and E and the triggers go through the Settings tab's sections, a click each", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    using Sounds = std::vector<Sound>;
    const Sounds one_click{Sound::CLICK};

    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_DISPLAY);
    CHECK(screen.take_sounds() == one_click);
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_MATCH);
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_SOUND);
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_SECTION, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_SOUND);
    CHECK(screen.take_sounds() == Sounds(6, Sound::CLICK));

    // A section's name in the title line, clicked: the page sounds its own
    // click, and the screen none more.
    ui.update({.width = WIDE, .height = TALL});
    const std::vector<std::string> asked = click(ui, ON_CONTROLS_SECTION_X, ON_TITLE_LINE_Y);
    CHECK(asked == std::vector<std::string>{"section:controls"});
    CHECK(ui.take_sounds() == one_click);
    CHECK(screen.apply_action(asked.front(), ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::SETTINGS_CONTROLS);
    CHECK(screen.take_sounds().empty());

    // The Game tab has one page, and so no sections there.
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_CONTROLS_SECTION_X, ON_TITLE_LINE_Y).empty());
}

TEST_CASE("the frame's tabs are the menu's tabs, in their order", "[app]") {
    std::ifstream file(must(base_folder()) / "pages" / "menu-frame.rml");
    REQUIRE(file);
    const std::string frame((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::regex tab_action(R"re(class="tab" action="([^"]+)")re");
    std::vector<MenuTab> tabs;
    for (auto found = std::sregex_iterator(frame.begin(), frame.end(), tab_action); found != std::sregex_iterator();
         ++found) {
        const auto action = wh::menu::action_named((*found)[1].str());
        REQUIRE(action);
        const auto* chosen = std::get_if<wh::menu::ChooseTab>(&action.value());
        REQUIRE(chosen != nullptr);
        tabs.push_back(chosen->tab);
    }

    CHECK(std::ranges::equal(tabs, wh::menu::MENU_TABS));
}

TEST_CASE("on a small window the Sound section keeps its names, and its sliders end in its window", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    // The slider Right moves with the mouse at x on the second row, the
    // section freshly open: UI music's when the mouse is on it, or else the
    // first, which the section opens on.
    const auto moved = [&ui, &screen](int width, int height, float x) {
        // Off the page's controls first, so none is under the mouse as the
        // section opens.
        CHECK(ui.apply(PointerMoved{.x = OFF_THE_WINDOW_X, .y = ON_SECOND_SETTING_Y}));
        CHECK(screen.apply_action("section:display", ui) == ScreenRequest::NONE);
        CHECK(screen.apply_action("section:sound", ui) == ScreenRequest::NONE);
        ui.update({.width = width, .height = height});
        CHECK(ui.apply(PointerMoved{.x = x, .y = ON_SECOND_SETTING_Y}));
        CHECK(ui.apply(KeyChanged{.key = Key::RIGHT, .down = true}));
        return ui.take_actions();
    };
    using Asked = std::vector<std::string>;
    const Asked first{"settings:sound:ui_audio:55"};
    const Asked second{"settings:sound:ui_music:55"};

    const auto [width, height, past_slider_x] = GENERATE(std::tuple(800, 600, 430.0F), std::tuple(640, 480, 345.0F));
    CAPTURE(width, height);
    CHECK(moved(width, height, ON_SETTING_NAME_X) == first);
    CHECK(moved(width, height, ON_NARROW_SLIDER_X) == second);
    CHECK(moved(width, height, past_slider_x) == first);
}

TEST_CASE("each press of the menu's keys and buttons that changes its page sounds a click, as its tab does", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    using Sounds = std::vector<Sound>;
    const Sounds click{Sound::CLICK};

    // A press, not its repeats or its release.
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.take_sounds() == click);
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true, .repeat = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = false}, ui));
    CHECK(screen.take_sounds().empty());

    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = false}, ui));
    CHECK(screen.take_sounds() == click);
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_UP, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_TAB, .down = true}, ui));
    CHECK(screen.take_sounds() == Sounds{Sound::CLICK, Sound::CLICK});

    // Back to the Game page, and on it, where it changes nothing, silence.
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.take_sounds() == click);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);
    CHECK(screen.take_sounds().empty());

    // A key that isn't the menu's is the pages', and sounds nothing here.
    CHECK_FALSE(screen.apply_input(KEY_A_DOWN, ui));
    CHECK(screen.take_sounds().empty());
}

TEST_CASE("Escape and B go back to the Game page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const Event back = GENERATE(Event{KeyChanged{.key = Key::ESCAPE, .down = true}},
                                Event{ActionChanged{.action = UIAction::BACK, .down = true}});
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_input(back, ui));
    CHECK(screen.page() == MenuPage::GAME);
    // On the Game page it does nothing, and is still the screen's.
    CHECK(screen.apply_input(back, ui));
    CHECK(screen.page() == MenuPage::GAME);
}

TEST_CASE("the keys and buttons that aren't the menu's go on to the pages", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK_FALSE(screen.apply_input(KEY_A_DOWN, ui));
    CHECK_FALSE(screen.apply_input(ENTER_DOWN, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::ACCEPT, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::DOWN, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(PointerMoved{.x = EMPTY_X, .y = EMPTY_Y}, ui));
    CHECK(screen.page() == MenuPage::GAME);
}

TEST_CASE("the tabs and Quit take a click, through the pages' template", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});

    const auto [x, tab, page] = GENERATE(std::tuple(ON_REPLAYS_X, "tab:replays", MenuPage::REPLAYS),
                                         std::tuple(ON_SETTINGS_X, "tab:settings", MenuPage::SETTINGS_GENERAL),
                                         std::tuple(ON_GAME_X, "tab:game", MenuPage::GAME));
    CAPTURE(tab);
    const std::vector<std::string> asked = click(ui, x, ON_TAB_BAR_Y);
    CHECK(asked == std::vector<std::string>{tab});
    for (const std::string& action : asked) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    CHECK(screen.page() == page);

    // The next page's Quit is where the last one's was.
    ui.update({.width = WIDE, .height = TALL});
    const std::vector<std::string> quit = click(ui, ON_QUIT_X, ON_TAB_BAR_Y);
    REQUIRE(quit.size() == 1);
    CHECK(screen.apply_action(quit.front(), ui) == ScreenRequest::QUIT);
    // The tab's click is the page's own.
    CHECK(screen.take_sounds().empty());
}

TEST_CASE("while a dialog shows over the menu, the menu's keys and buttons are the dialog's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    const std::filesystem::path folder = must(base_folder());
    MenuScreen screen = must(menu_screen(ui, folder));
    if (const auto shown = ui.show("question", folder / "pages" / "settings-general.rml", PageLayer::DIALOG); !shown) {
        FAIL(shown.error());
    }

    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_SECTION, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);

    ui.hide("question");
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.page() == MenuPage::REPLAYS);
}

TEST_CASE("while a text field has the focus, Q and E and the menu's other keys are the field's, but not back",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const TempFolder folder("wh-app-core-tests");
    const std::filesystem::path field = folder.root() / "field.rml";
    std::ofstream(field) << R"(<rml><head/><body><input type="text" autofocus=""/></body></rml>)";
    if (const auto shown = ui.show("field", field, PageLayer::MENU); !shown) {
        FAIL(shown.error());
    }

    REQUIRE(ui.text_field_focused());

    for (const Key key : {Key::Q, Key::E, Key::PAGE_DOWN, Key::PAGE_UP}) {
        CAPTURE(key);
        CHECK_FALSE(screen.apply_input(KeyChanged{.key = key, .down = true}, ui));
    }

    CHECK(screen.page() == MenuPage::GAME);
    // Escape and B type nothing: they are the menu's way back.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
}

TEST_CASE("a page that can't be shown leaves the menu where it was", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    // The Game page and what it needs, without the Replays page.
    const TempFolder folder("wh-app-core-tests");
    const std::filesystem::path pages = must(base_folder()) / "pages";
    std::filesystem::create_directories(folder.root() / "pages");
    for (const char* file : {"base.rcss", "menu.rcss", "menu-frame.rml", "game.rml", "kind-local.png",
                             "kind-wormnet.png", "kind-steam.png", "settings-general.rml"}) {
        std::filesystem::copy_file(pages / file, folder.root() / "pages" / file);
    }

    MenuScreen screen = must(menu_screen(ui, folder.root()));
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::GAME);
    // A key that would show it changes nothing, and sounds nothing.
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);
    CHECK(screen.take_sounds().empty());
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_UP, .down = true}, ui));
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);

    // From a Settings section too, and its title line keeps its sections.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_CONTROLS_SECTION_X, ON_TITLE_LINE_Y) == std::vector<std::string>{"section:controls"});
}

TEST_CASE("on the Game page with nothing lit an arrow lights Quit, which asks to quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    // Wide enough that the buttons at the foot leave the left edge empty.
    ui.update({.width = WIDE, .height = TALL});
    constexpr float LEFT_EDGE_X = 6.0F;
    constexpr float LEFT_EDGE_Y = 400.0F;

    // A click on the page puts the lit row out; up from the page is its last
    // button.
    CHECK(ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = LEFT_EDGE_X, .y = LEFT_EDGE_Y}));
    CHECK(ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = LEFT_EDGE_X, .y = LEFT_EDGE_Y}));
    CHECK(ui.apply(UP_DOWN));
    CHECK(ui.apply(ENTER_DOWN));
    const std::vector<std::string> actions = ui.take_actions();
    REQUIRE(actions.size() == 1);
    CHECK(screen.apply_action(actions.front(), ui) == ScreenRequest::QUIT);
}

TEST_CASE("the Game page opens on Local Game, and down goes through the kinds of game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    using Sounds = std::vector<Sound>;
    const auto press = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    };

    // Local Game's row takes a press and asks for Match setup, as PLAY
    // does.
    CHECK(MenuScreen::focused(ui) == "kind-local");
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    // WormNET asks for its games.
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "kind-wormnet");
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::CLICK});
    // A Steam game comes later: its row refuses a press.
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "kind-steam");
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::REFUSED});

    CHECK(ui.take_actions() == std::vector<std::string>{"game:play", "game:join"});
}

TEST_CASE(
    "WormNET shows its games room by room under the Game tab: the arrows go through the rooms' heads and their "
    "games, X asks for them again, and back is on its row",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:join", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::JOIN_GAME);
    ui.update({.width = WIDE, .height = TALL});
    const auto press = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = WIDE, .height = TALL});
    };
    const auto press_in_vain = [&ui](Key key) {
        std::ignore = ui.apply(KeyChanged{.key = key, .down = true});
        std::ignore = ui.apply(KeyChanged{.key = key, .down = false});
    };

    // With no game listed the page's tab has the focus, over the local
    // network's head, and JOIN GAME under it.
    CHECK(MenuScreen::focused(ui) == "tab-game");
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "join-row-0");
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "join-game");
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "join-row-0");
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "tab-game");

    // Three games, as the app shows them once they are read: one on the
    // local network, and one in each of two rooms, with a room with none
    // between them.
    std::vector<wh::wormnet::ListedGame> local(1);
    local[0].name = "Garden";
    local[0].local_network = true;
    std::vector<wh::wormnet::ListedGame> games(2);
    games[0].name = "Normal game";
    games[0].channel = "#AnythingGoes";
    games[1].name = "Rope race";
    games[1].channel = "#RopersHeaven";
    const std::vector<wh::wormnet::ListedRoom> rooms{
        {.name = "#AnythingGoes", .topic = "Open games", .players = 27, .games = {games[0]}, .read = true},
        {.name = "#Help", .topic = "Ask here", .players = 2, .games = {}, .read = true},
        {.name = "#RopersHeaven", .topic = "", .players = 3, .games = {games[1]}, .read = true}};
    wh::rmlui::PageValues values;
    wh::app::show_join_game(ui, {.local = local, .rooms = rooms, .status = {}, .lit = std::nullopt}, values);
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = ui.take_shown();
    std::ignore = ui.take_sounds();

    // Down from any tab is the first row, a head; each row, head or game,
    // tells which it is as it is lit, an empty room's head too; and left and
    // right of a row is nothing.
    REQUIRE(MenuScreen::focus(ui, "tab-settings"));
    std::vector<wh::rmlui::ShownText> lit;
    for (std::size_t row = 0; row < 7; ++row) {
        press(Key::DOWN);
        CHECK(MenuScreen::focused(ui) == wh::app::join_row_id(row));
        press_in_vain(Key::LEFT);
        press_in_vain(Key::RIGHT);
        CHECK(MenuScreen::focused(ui) == wh::app::join_row_id(row));
        lit.push_back({.model = "join", .name = "lit", .text = std::to_string(row)});
    }
    CHECK(ui.take_shown() == lit);

    // A game on WormNET asks to be joined as it is pressed, by its row.
    std::ignore = ui.take_sounds();
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"join:game:6"});
    // JOIN GAME under the rows asks for the lit game, once the app says
    // which.
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "join-game");
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::HOVER, Sound::REFUSED});
    CHECK(ui.take_actions().empty());
    wh::app::show_join_game(ui, {.local = local, .rooms = rooms, .status = {}, .lit = std::size_t{6}}, values);
    ui.update({.width = WIDE, .height = TALL});
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"join:game:6"});
    // A game on the local network asks to be joined as it is pressed, by
    // its row, as one on WormNET does.
    REQUIRE(MenuScreen::focus(ui, "join-row-1"));
    std::ignore = ui.take_sounds();
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"join:game:1"});
    // Up from JOIN GAME is the last row while none is lit, and the lit one
    // once the app says which; up from the first row is the page's tab.
    wh::app::show_join_game(ui, {.local = local, .rooms = rooms, .status = {}, .lit = std::nullopt}, values);
    REQUIRE(MenuScreen::focus(ui, "join-game"));
    ui.update({.width = WIDE, .height = TALL});
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "join-row-6");
    wh::app::show_join_game(ui, {.local = local, .rooms = rooms, .status = {}, .lit = std::size_t{0}}, values);
    press(Key::DOWN);
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "join-row-0");
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "tab-game");

    // The line that says a room has no game is its head's own, so it comes
    // into view with the head.
    const wh::rmlui::PageBox with_games = ui.box("menu", "join-row-2").value();
    const wh::rmlui::PageBox empty = ui.box("menu", "join-row-4").value();
    CHECK(empty.height > with_games.height);

    // A head pressed asks for a game hosted in its section, by its row: a
    // room's, and the local network's.
    REQUIRE(MenuScreen::focus(ui, "join-row-4"));
    std::ignore = ui.take_sounds();
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"join:host:4"});
    REQUIRE(MenuScreen::focus(ui, "join-row-0"));
    std::ignore = ui.take_sounds();
    press(Key::RETURN);
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"join:host:0"});

    // X, or F6, asks for the games to be read again.
    const Event read = GENERATE(Event{KeyChanged{.key = Key::F6, .down = true}},
                                Event{ActionChanged{.action = UIAction::ALTERNATE, .down = true}});
    CHECK(ui.apply(read));
    CHECK(ui.take_actions() == std::vector<std::string>{"join:read"});

    // Back is the Game page, on the row that opened this one.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "kind-wormnet");
    CHECK(logs.warnings().empty());
}

TEST_CASE("every WormNET room comes into view with the arrows, however few games there are and wherever they are",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:join", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    const auto press = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = WIDE, .height = TALL});
    };

    // More rooms than the list has room for: a game in the first, or in the
    // last, or none at all.
    constexpr std::size_t ROOMS = 12;
    std::vector<wh::wormnet::ListedRoom> rooms(ROOMS);
    for (std::size_t room = 0; room < ROOMS; ++room) {
        rooms[room].name = std::format("#Room{}", room);
        rooms[room].read = true;
    }
    wh::wormnet::ListedGame game;
    game.name = "Normal game";
    const auto with_game = GENERATE(std::optional<std::size_t>{std::size_t{0}}, std::optional<std::size_t>{ROOMS - 1},
                                    std::optional<std::size_t>{});
    if (with_game) {
        rooms[*with_game].games.push_back(game);
    }
    // Under the local network's head, with no game.
    const std::size_t count = 1 + ROOMS + (with_game ? 1 : 0);

    wh::rmlui::PageValues values;
    wh::app::show_join_game(ui, {.local = {}, .rooms = rooms, .status = {}, .lit = std::nullopt}, values);
    ui.update({.width = WIDE, .height = TALL});
    const wh::rmlui::PageBox list = ui.box("menu", "join-list").value();
    const auto in_view = [&ui, &list](std::size_t row) {
        const std::optional<wh::rmlui::PageBox> shown = ui.box("menu", wh::app::join_row_id(row));
        return shown && shown->top >= list.top && shown->top + shown->height <= list.top + list.height;
    };
    // The list is longer than its window.
    REQUIRE_FALSE(in_view(count - 1));

    // Down from the tab goes through every row, each in view as it is lit,
    // and on to JOIN GAME; up goes back through them to the tab.
    REQUIRE(MenuScreen::focus(ui, "tab-game"));
    for (std::size_t row = 0; row < count; ++row) {
        press(Key::DOWN);
        REQUIRE(MenuScreen::focused(ui) == wh::app::join_row_id(row));
        CHECK(in_view(row));
    }
    press(Key::DOWN);
    CHECK(MenuScreen::focused(ui) == "join-game");
    for (std::size_t row = count; row-- > 0;) {
        press(Key::UP);
        REQUIRE(MenuScreen::focused(ui) == wh::app::join_row_id(row));
        CHECK(in_view(row));
    }
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(in_view(0));
    CHECK(logs.warnings().empty());
}

TEST_CASE("the WormNET page's JOIN GAME has no LATER tag with a game on the local network lit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // 1280 dp across, and 740, where the button is narrower.
    static constexpr int NARROW = 740;
    const int width = GENERATE(WIDE, NARROW);
    CAPTURE(width);
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:join", ui) == ScreenRequest::NONE);
    // A game on the local network lit, high on the list.
    std::vector<wh::wormnet::ListedGame> local(1);
    local[0].name = "Garden";
    local[0].local_network = true;
    wh::rmlui::PageValues values;
    wh::app::show_join_game(ui, {.local = local, .rooms = {}, .status = {}, .lit = std::size_t{1}}, values);
    ui.update({.width = width, .height = TALL});
    const wh::testing::Picture drawn =
        wh::testing::draw_offscreen(window.device, window.window, static_cast<std::uint32_t>(width), TALL,
                                    {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                    [&ui](const wh::sdl::CommandBuffer& buffer,
                                          const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });

    // A LATER tag's colour is nowhere in the frame's lower half, where
    // JOIN GAME is.
    constexpr wh::testing::Colour TAG{0x4A, 0x3A, 0x75, 0xFF};
    std::size_t tagged = 0;
    for (std::uint32_t y = drawn.height / 2; y < drawn.height; ++y) {
        for (std::uint32_t x = 0; x < drawn.width; ++x) {
            tagged += drawn.at(x, y) == TAG ? 1U : 0U;
        }
    }

    CHECK(tagged == 0);
}

TEST_CASE("the Game page's footer and PLAY tell what the key presses: a lit row, PLAY or EDIT TEAMS", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));

    // The frame with `id` lit.
    const auto lit = [&](std::string_view id) {
        REQUIRE(MenuScreen::focus(ui, id));
        ui.update({.width = WIDE, .height = TALL});
        return wh::testing::draw_offscreen(window.device, window.window, WIDE, TALL,
                                           {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                           [&ui](const wh::sdl::CommandBuffer& buffer,
                                                 const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });
    };
    // A frame's lines from `top` down, `left` to `right` of each.
    using Lines = std::vector<wh::testing::Colour>;
    const auto part = [](const wh::testing::Picture& drawn, std::uint32_t left, std::uint32_t top, std::uint32_t right,
                         std::uint32_t bottom) {
        Lines lines;
        for (std::uint32_t y = top; y < bottom; ++y) {
            for (std::uint32_t x = left; x < right; ++x) {
                lines.push_back(drawn.at(x, y));
            }
        }

        return lines;
    };
    // The footer right of its help.
    constexpr std::uint32_t FOOT_TALL = 38;
    const auto foot = [&part](const wh::testing::Picture& drawn) {
        return part(drawn, drawn.width / 2, drawn.height - FOOT_TALL, drawn.width, drawn.height);
    };
    // PLAY: 228 dp wide and 69 high, 28 from the window's right and 58 from
    // its bottom.
    constexpr std::uint32_t PLAY_LEFT = 256;
    constexpr std::uint32_t PLAY_RIGHT = 28;
    constexpr std::uint32_t PLAY_TOP = 127;
    constexpr std::uint32_t PLAY_BOTTOM = 58;
    const auto play = [&part](const wh::testing::Picture& drawn) {
        return part(drawn, drawn.width - PLAY_LEFT, drawn.height - PLAY_TOP, drawn.width - PLAY_RIGHT,
                    drawn.height - PLAY_BOTTOM);
    };

    const wh::testing::Picture on_wormnet = lit("kind-wormnet");
    const wh::testing::Picture on_local = lit("kind-local");
    const wh::testing::Picture on_steam = lit("kind-steam");
    const wh::testing::Picture on_play = lit("play-face");
    const wh::testing::Picture on_teams = lit("edit-teams");
    const wh::testing::Picture on_tab = lit("tab-game");

    // The key plays only where the footer's hint says so: WormNET's row
    // opens its page, and the hint is the rows' own. Whole frames' lines
    // aren't for the report of a failure.
    CHECK((foot(on_wormnet) == foot(on_local)));
    CHECK((foot(on_wormnet) == foot(on_steam)));
    CHECK((foot(on_wormnet) != foot(on_play)));
    CHECK((foot(on_teams) != foot(on_wormnet)));
    CHECK((foot(on_teams) != foot(on_play)));

    // PLAY shows its key while nothing else on the page takes the key, as
    // with the page's tab lit, and none while a row or EDIT TEAMS is lit.
    CHECK((play(on_wormnet) == play(on_teams)));
    CHECK((play(on_local) == play(on_teams)));
    CHECK((play(on_steam) == play(on_teams)));
    CHECK((play(on_tab) != play(on_teams)));
}

TEST_CASE("on the Game page the arrows go down the rows to PLAY and back up them to the Game tab, and never sideways",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    const auto press = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    };
    // A key that goes nowhere isn't the page's.
    const auto press_in_vain = [&ui](Key key) {
        std::ignore = ui.apply(KeyChanged{.key = key, .down = true});
        std::ignore = ui.apply(KeyChanged{.key = key, .down = false});
    };

    // Left and right of a row is nothing to go to.
    for (const char* row : {"kind-local", "kind-wormnet", "kind-steam"}) {
        CHECK(MenuScreen::focused(ui) == row);
        press_in_vain(Key::LEFT);
        CHECK(MenuScreen::focused(ui) == row);
        press_in_vain(Key::RIGHT);
        CHECK(MenuScreen::focused(ui) == row);
        press(Key::DOWN);
    }

    // Under the last row is PLAY, not EDIT TEAMS.
    CHECK(MenuScreen::focused(ui) == "play-face");
    // Up from PLAY is the row there is to play, not the nearest.
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "kind-local");
    press(Key::DOWN);
    press(Key::DOWN);
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "kind-wormnet");
    press(Key::UP);
    // Over the first row is the Game tab.
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "tab-game");
}

TEST_CASE("PLAY and the Local Game row ask for Match setup, and EDIT TEAMS, left of PLAY, for the saved teams",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    using Sounds = std::vector<Sound>;
    const auto press = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    };

    REQUIRE(MenuScreen::focus(ui, "play-face"));
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::CLICK});
    press(Key::UP);
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::CLICK});
    REQUIRE(MenuScreen::focus(ui, "play-face"));
    press(Key::LEFT);
    CHECK(MenuScreen::focused(ui) == "edit-teams");
    press(Key::RETURN);
    CHECK(ui.take_sounds() == Sounds{Sound::HOVER, Sound::CLICK});
    CHECK(ui.take_actions() == std::vector<std::string>{"game:play", "game:play", "game:teams"});

    // Up from EDIT TEAMS is Local Game too.
    press(Key::UP);
    CHECK(MenuScreen::focused(ui) == "kind-local");
}

TEST_CASE("on a short window the Game page's rows end above PLAY", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    // 1280 by 720 pixels at 1.5x is 853 by 480 dp: PLAY's top is about 529
    // pixels down, and the rows end 140 dp above the bottom, at 510.
    ui.set_scale(1.5F);
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = ui.take_sounds();

    constexpr float ON_JOIN_X = 1000.0F;
    constexpr float ABOVE_PLAY_Y = 520.0F;
    CHECK(
        ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = ON_JOIN_X, .y = ABOVE_PLAY_Y}));
    CHECK(ui.apply(
        PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = ON_JOIN_X, .y = ABOVE_PLAY_Y}));
    CHECK(ui.take_sounds().empty());
}

namespace {

// The Game page as it draws in a window 1280 pixels wide and `height` high,
// at `scale`.
wh::testing::Picture drawn_game_page(int height, float scale) {
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.set_scale(scale);
    ui.update({.width = WIDE, .height = height});
    return wh::testing::draw_offscreen(window.device, window.window, WIDE, static_cast<std::uint32_t>(height),
                                       {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                       [&ui](const wh::sdl::CommandBuffer& buffer,
                                             const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });
}

// In dp: the Game page's rows lie between the title line, 112 down, and the
// help line, under 130 above the bottom. A row's words start right of its
// picture and are well short of 600 across, and from there to 700 a row is
// its face alone, the lit row's lighter.
constexpr float ROWS_TOP = 112.0F;
constexpr float ROWS_FOOT = 130.0F;
constexpr float WORDS_LEFT = 180.0F;
constexpr float WORDS_RIGHT = 600.0F;
constexpr float NO_WORDS = 700.0F;
constexpr wh::testing::Colour ROW_FACE{0x2E, 0x1F, 0x55, 0xFF};
constexpr wh::testing::Colour LIT_ROW_FACE{0x3D, 0x2A, 0x6B, 0xFF};

}  // namespace

TEST_CASE("on a short window the Game page's rows close up around their words, and on a shorter one lose their labels",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // 1280 by 540 pixels, and 1280 by 720 at 1.5x, which is 853 by 480 dp:
    // under 570 dp the rows close up, and under 520 their labels go.
    struct Short {
        int height;
        float scale;
        std::size_t lines;
    };

    constexpr int CLOSED_UP_TALL = 540;
    constexpr float LARGER = 1.5F;
    const auto [height, scale, lines] = GENERATE(Short{.height = CLOSED_UP_TALL, .scale = 1.0F, .lines = 3},
                                                 Short{.height = TALL, .scale = LARGER, .lines = 2});
    CAPTURE(height, scale);
    const wh::testing::Picture drawn = drawn_game_page(height, scale);
    const auto pixel = [scale](float dp) { return static_cast<std::uint32_t>(dp * scale); };
    // Whether a line of the frame shows words: anything other across them
    // than right of them.
    const auto has_words = [&drawn, &pixel](std::uint32_t y) {
        for (std::uint32_t x = pixel(WORDS_LEFT); x < pixel(WORDS_RIGHT); ++x) {
            if (drawn.at(x, y) != drawn.at(pixel(NO_WORDS), y)) {
                return true;
            }
        }

        return false;
    };
    const auto on_face = [&drawn, &pixel](std::uint32_t y) {
        const wh::testing::Colour under = drawn.at(pixel(NO_WORDS), y);
        return under == ROW_FACE || under == LIT_ROW_FACE;
    };

    // The lines of words down the rows, and those nearer than the closed-up
    // row's padding to its border, or past it.
    constexpr float PADDING = 4.0F;
    const std::uint32_t clear = pixel(PADDING);
    std::size_t shown = 0;
    std::size_t crowded = 0;
    bool in_words = false;
    for (std::uint32_t y = pixel(ROWS_TOP); y < pixel((static_cast<float>(height) / scale) - ROWS_FOOT); ++y) {
        const bool words = has_words(y);
        bool roomy = true;
        for (std::uint32_t near = y - clear; near <= y + clear; ++near) {
            roomy = roomy && on_face(near);
        }

        crowded += words && !roomy ? 1 : 0;
        shown += words && !in_words ? 1 : 0;
        in_words = words;
    }

    // Each row's label, title and note, or its title and note.
    constexpr std::size_t ROWS = 3;
    CHECK(shown == ROWS * lines);
    CHECK(crowded == 0);
}

TEST_CASE("the Game page's rows are no taller closed up than at their own height", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // The first row's height: its lines down the frame, to the gap under it.
    const auto row_height = [](int height) {
        const wh::testing::Picture drawn = drawn_game_page(height, 1.0F);
        constexpr auto COLUMN = static_cast<std::uint32_t>(NO_WORDS);
        const auto clear = [&drawn](std::uint32_t y) { return drawn.at(COLUMN, y) == wh::testing::Colour{}; };
        auto top = static_cast<std::uint32_t>(ROWS_TOP);
        while (top < drawn.height && clear(top)) {
            ++top;
        }

        std::uint32_t bottom = top;
        while (bottom < drawn.height && !clear(bottom)) {
            ++bottom;
        }

        return bottom - top;
    };

    // The shortest window with the rows at their own height, and one a dp
    // shorter, where they close up.
    constexpr int OWN_HEIGHT_TALL = 570;
    const std::uint32_t own = row_height(OWN_HEIGHT_TALL);
    CHECK(own > 0);
    CHECK(row_height(OWN_HEIGHT_TALL - 1) <= own);
}

TEST_CASE("a menu screen opens on the tab it is given, and a hidden one shows no page until it shows again", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    CHECK(screen.page() == MenuPage::REPLAYS);
    ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"tab:replays"});

    MenuScreen::hide(ui);
    CHECK_FALSE(ui.shows(PageLayer::MENU));
    CHECK_FALSE(ui.apply(KEY_A_DOWN));

    // Shown again, on the page it was on.
    REQUIRE(screen.show_again(ui).has_value());
    CHECK(ui.shows(PageLayer::MENU));
    CHECK(screen.page() == MenuPage::REPLAYS);
    ui.update({.width = WIDTH, .height = HEIGHT});
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"tab:replays"});
}

TEST_CASE("on the Replays page the arrows go down the recordings, and never reach Quit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    // What Enter presses after `keys` from the page as it opens. One
    // interface takes every case: the page opens afresh from another tab.
    const auto pressed_after = [&](const std::vector<Key>& keys) {
        CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
        CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
        wh::app::show_replays(ui, {.has_game = true, .entries = entries});
        ui.update({.width = WIDE, .height = TALL});
        for (const Key key : keys) {
            CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
            CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
            follow_lit_row(ui, entries);
            ui.update({.width = WIDE, .height = TALL});
        }

        CHECK(ui.apply(ENTER_DOWN));
        std::vector<std::string> pressed = ui.take_actions();
        // Let go for the next case.
        static_cast<void>(ui.apply(KeyChanged{.key = Key::RETURN, .down = false}));
        return pressed;
    };

    const std::array<std::pair<std::vector<Key>, std::string_view>, 15> cases{{
        {{}, "tab:replays"},
        {{Key::DOWN}, "replays:play:0"},
        {{Key::DOWN, Key::DOWN}, "replays:play:1"},
        {{Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN}, "replays:play:2"},
        {{Key::DOWN, Key::LEFT}, "replays:play:0"},
        {{Key::DOWN, Key::DOWN, Key::UP}, "replays:play:0"},
        {{Key::DOWN, Key::UP}, "tab:replays"},
        {{Key::LEFT, Key::DOWN}, "replays:play:0"},
        {{Key::RIGHT, Key::DOWN}, "replays:play:0"},
        // Right on a row is the card's PLAY REPLAY, which plays that row;
        // right and down of it is nothing, and left and up the row again.
        {{Key::DOWN, Key::DOWN, Key::RIGHT}, "replays:play:1"},
        {{Key::DOWN, Key::DOWN, Key::RIGHT, Key::RIGHT}, "replays:play:1"},
        {{Key::DOWN, Key::DOWN, Key::RIGHT, Key::DOWN}, "replays:play:1"},
        {{Key::DOWN, Key::DOWN, Key::RIGHT, Key::LEFT, Key::DOWN}, "replays:play:2"},
        {{Key::DOWN, Key::DOWN, Key::RIGHT, Key::UP, Key::DOWN}, "replays:play:2"},
        {{Key::DOWN, Key::RIGHT, Key::LEFT, Key::UP}, "tab:replays"},
    }};
    for (std::size_t index = 0; index < cases.size(); ++index) {
        const auto& [keys, pressed] = cases.at(index);
        CAPTURE(index, pressed);
        CHECK(pressed_after(keys) == std::vector<std::string>{std::string(pressed)});
        CHECK(screen.page() == MenuPage::REPLAYS);
    }
}

TEST_CASE("a click on a recording's row asks to play it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_ROWS_X, ON_FIRST_ROW_Y) == std::vector<std::string>{"replays:play:0"});
    // Under the three rows the list is empty.
    CHECK(click(ui, ON_ROWS_X, ON_LAST_ROW_Y).empty());
}

TEST_CASE("the Replays card tells about the lit row, and its PLAY REPLAY plays that row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    // Down from the tab lights the first row, and again the second.
    const std::size_t lit = GENERATE(0U, 1U);
    CAPTURE(lit);
    for (std::size_t down = 0; down <= lit; ++down) {
        CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
        follow_lit_row(ui, entries);
        ui.update({.width = WIDE, .height = TALL});
    }

    // With the focus on the button, the arrows lead nowhere but back to the
    // lit row, never to Quit or to another tab. A click puts the focus back
    // on the button for each.
    for (const Key key : {Key::UP, Key::LEFT, Key::RIGHT, Key::DOWN}) {
        CAPTURE(key);
        CHECK(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y) ==
              std::vector<std::string>{std::format("replays:play:{}", lit)});
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        CHECK(ui.apply(ENTER_DOWN));
        CHECK(ui.take_actions() == std::vector<std::string>{std::format("replays:play:{}", lit)});
        static_cast<void>(ui.apply(KeyChanged{.key = Key::RETURN, .down = false}));
        ui.update({.width = WIDE, .height = TALL});
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("the Replays card goes as the list is shown again, until a row is lit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
    follow_lit_row(ui, entries);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y) == std::vector<std::string>{"replays:play:0"});

    // The tab opened again lists the folder read again, with no row lit.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y).empty());
    CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
    follow_lit_row(ui, entries);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y) == std::vector<std::string>{"replays:play:0"});
}

TEST_CASE("with no card shown, Right keeps the focus on the row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    // The row is lit, but the card isn't filled from it.
    for (const Key key : {Key::DOWN, Key::RIGHT}) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = WIDE, .height = TALL});
    }

    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"replays:play:0"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("a recording too old to play has no button on its card, and Right keeps the focus on its row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    std::vector<ReplayEntry> entries = recordings(3);
    entries.front().too_old = true;
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    for (const Key key : {Key::DOWN, Key::RIGHT}) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        follow_lit_row(ui, entries);
        ui.update({.width = WIDE, .height = TALL});
    }

    CHECK(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y).empty());
    // The row keeps its action: playing it says why it doesn't play.
    CHECK(MenuScreen::focus(ui, wh::app::replay_row_id(0)));
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"replays:play:0"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("with no row lit, the Replays card has no button to press", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(3);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_CARD_PLAY_X, ON_CARD_PLAY_Y).empty());
}

TEST_CASE("the Replays page's list scrolls to the row the arrows reach", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const std::vector<ReplayEntry> entries = recordings(MANY);
    wh::app::show_replays(ui, {.has_game = true, .entries = entries});
    ui.update({.width = WIDE, .height = TALL});
    for (std::size_t press = 0; press < MANY; ++press) {
        CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = false}));
    }

    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"replays:play:59"});
    // The last recording is where the last row shows.
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_ROWS_X, ON_LAST_ROW_Y) == std::vector<std::string>{"replays:play:59"});
}

TEST_CASE("the Replays page reads every value it names, whatever it shows", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    ui.update({.width = WIDE, .height = TALL});

    const std::vector<ReplayEntry> entries = recordings(3);
    const std::vector<ReplayEntry> too_many = recordings(wh::app::MOST_REPLAYS_LISTED + 1);
    for (const wh::app::ReplaysShown& shown :
         {wh::app::ReplaysShown{.has_game = true, .entries = {}},
          wh::app::ReplaysShown{.has_game = true, .entries = too_many},
          wh::app::ReplaysShown{.has_game = true, .entries = entries}, wh::app::ReplaysShown{}}) {
        wh::app::show_replays(ui, shown);
        ui.update({.width = WIDE, .height = TALL});
    }

    // A card with what a file tells, of a recording too old to play and of
    // one that plays.
    std::vector<ReplayEntry> old = recordings(2);
    old.front().too_old = true;
    wh::app::show_replays(ui, {.has_game = true, .entries = old});
    wh::game::ReplayFacts facts{
        .logic_version = 0,
        .made_by_3_8_1 = false,
        .teams = {{.name = "1-UP", .alliance = 0, .worms = 4}, {.name = "2-UP", .alliance = 1, .worms = 4}},
        .length_ms = 872'000U};
    wh::app::show_replay_card(ui, old, 0, facts);
    ui.update({.width = WIDE, .height = TALL});
    facts.logic_version = 500;
    facts.made_by_3_8_1 = true;
    wh::app::show_replay_card(ui, old, 1, facts);
    ui.update({.width = WIDE, .height = TALL});
    // With its map, and without.
    wh::app::show_replay_map(ui, wh::game::MapPicture{.width = wh::game::MAP_PICTURE_WIDTH,
                                                      .height = wh::game::MAP_PICTURE_HEIGHT,
                                                      .rgba = std::vector<std::uint8_t>(MAP_BYTES, BLUE_BYTE)});
    ui.update({.width = WIDE, .height = TALL});
    wh::app::show_replay_map(ui, std::nullopt);
    ui.update({.width = WIDE, .height = TALL});

    // RmlUi warns of a name a page reads that its model doesn't have.
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("a map picture the card can't show is an error, and the card shows no map", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    const MenuScreen screen = must(menu_screen(ui, must(base_folder()), MenuTab::REPLAYS));
    const CapturedLogs logs;
    wh::app::show_replay_map(ui, wh::game::MapPicture{.width = 2, .height = 2, .rgba = {1, 2, 3}});
    REQUIRE(logs.warnings().size() == 1);
    CHECK(logs.warnings().front().level == spdlog::level::err);
}

TEST_CASE("each of the Sound section's sliders is at its volume, and stops at either end", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int NEAR_FULL = 95;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    Settings settings;
    for (const Volume which : Settings::Sound::VOLUMES) {
        settings.sound.volume(which) = NEAR_FULL;
    }

    must(wh::app::add_settings_model(ui, settings));
    must(wh::app::add_sections_model(ui));
    must(wh::app::add_version_model(ui));
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(screen.apply_action("section:sound", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    const auto tap = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    };

    // The section opens on the first slider; each of the others is one down
    // from the one before, with a hover. Its moves are silent.
    for (const Volume which : Settings::Sound::VOLUMES) {
        const std::string_view name = Settings::Sound::name(which);
        CAPTURE(name);
        if (which != Settings::Sound::VOLUMES.front()) {
            std::ignore = ui.take_sounds();
            tap(Key::DOWN);
            CHECK(ui.take_sounds() == std::vector{Sound::HOVER});
        }

        tap(Key::RIGHT);
        tap(Key::RIGHT);
        CHECK(ui.take_actions() == std::vector{std::format("settings:sound:{}:100", name)});
        CHECK(ui.take_sounds().empty());

        // Silent, from the settings.
        settings.sound.volume(which) = 0;
        wh::app::show_settings(ui, settings);
        ui.update({.width = WIDE, .height = TALL});
        tap(Key::LEFT);
        tap(Key::RIGHT);
        CHECK(ui.take_actions() == std::vector{std::format("settings:sound:{}:5", name)});
    }
}

TEST_CASE("the Welcome page keeps the menu's tabs, sections and way back from it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = welcome_screen(ui);
    CHECK(screen.page() == MenuPage::WELCOME);
    for (const char* action : {"tab:settings", "tab:replays", "section:next", "section:sound"}) {
        CAPTURE(action);
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        CHECK(screen.page() == MenuPage::WELCOME);
    }

    for (const Event& moved : {Event{KeyChanged{.key = Key::ESCAPE, .down = true}},
                               Event{ActionChanged{.action = UIAction::BACK, .down = true}},
                               Event{KeyChanged{.key = Key::PAGE_DOWN, .down = true}},
                               Event{ActionChanged{.action = UIAction::NEXT_TAB, .down = true}},
                               Event{KeyChanged{.key = Key::E, .down = true}},
                               Event{ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}}}) {
        CAPTURE(moved.index());
        std::ignore = screen.apply_input(moved, ui);
        CHECK(screen.page() == MenuPage::WELCOME);
    }

    CHECK(screen.apply_action("quit", ui) == ScreenRequest::QUIT);
}

TEST_CASE("on the Welcome page with a usable folder, Enter uses it and F6 or X chooses another", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = welcome_screen(ui);
    ui.update({.width = WIDE, .height = TALL});
    wh::app::show_welcome(ui, found_in_steam());
    ui.update({.width = WIDE, .height = TALL});

    CHECK(ui.apply(ENTER_DOWN));
    const std::vector<std::string> used = ui.take_actions();
    CHECK(used == std::vector<std::string>{"welcome:use-folder"});
    CHECK(screen.apply_action("welcome:use-folder", ui) == ScreenRequest::USE_FOUND_FOLDER);

    const Event choose = GENERATE(Event{KeyChanged{.key = Key::F6, .down = true}},
                                  Event{ActionChanged{.action = UIAction::ALTERNATE, .down = true}});
    CHECK(ui.apply(choose));
    const std::vector<std::string> chosen = ui.take_actions();
    CHECK(chosen == std::vector<std::string>{"settings:game-folder"});
    CHECK(screen.apply_action("settings:game-folder", ui) == ScreenRequest::CHOOSE_GAME_FOLDER);
    CHECK(screen.page() == MenuPage::WELCOME);
}

TEST_CASE("on the Welcome page with no usable folder, Enter chooses one", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = welcome_screen(ui);
    ui.update({.width = WIDE, .height = TALL});
    const wh::app::WelcomeShown shown =
        GENERATE(wh::app::WelcomeShown{}, wh::app::WelcomeShown{.folder = std::filesystem::path("D:/Downloads"),
                                                                .source = wh::app::FolderSource::CHOSEN,
                                                                .check = {.program = true}});
    wh::app::show_welcome(ui, shown);
    ui.update({.width = WIDE, .height = TALL});

    CHECK(ui.apply(ENTER_DOWN));
    const std::vector<std::string> actions = ui.take_actions();
    CHECK(actions == std::vector<std::string>{"settings:game-folder"});
    CHECK(screen.page() == MenuPage::WELCOME);
}

TEST_CASE("the Welcome page shows the WormNET name beside the name only where it isn't the name typed", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen screen = welcome_screen(ui);
    wh::app::show_welcome(ui, found_in_steam());
    Settings settings;
    settings.player.name = "Piotr";
    wh::app::show_settings(ui, settings);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "welcome-wormnet-name"));

    // A name often has a space or a letter WormNET has no place for.
    settings.player.name = "Piotr \xC5\xBB";
    wh::app::show_settings(ui, settings);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "welcome-wormnet-name"));
    CHECK(screen.page() == MenuPage::WELCOME);
}

TEST_CASE("while the Welcome page's name field has the focus, the foot says to type and offers no folder keys",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = welcome_screen(ui);
    ui.update({.width = WIDE, .height = TALL});
    wh::app::show_welcome(ui, found_in_steam());
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_typing(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "use-hint"));
    CHECK(ui.box("menu", "choose-hint"));

    REQUIRE(ui.focus("menu", "welcome-name"));
    screen.follow_typing(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(ui.box("menu", "use-hint"));
    CHECK_FALSE(ui.box("menu", "choose-hint"));

    // The focus goes back to a button, or a click off the controls takes
    // it from the field.
    const bool clicked = GENERATE(false, true);
    CAPTURE(clicked);
    if (clicked) {
        std::ignore = ui.apply(PointerMoved{.x = OFF_THE_WELCOME_X, .y = OFF_THE_WELCOME_Y});
        std::ignore = ui.apply(PointerButtonChanged{
            .button = PointerButton::LEFT, .down = true, .x = OFF_THE_WELCOME_X, .y = OFF_THE_WELCOME_Y});
        std::ignore = ui.apply(PointerButtonChanged{
            .button = PointerButton::LEFT, .down = false, .x = OFF_THE_WELCOME_X, .y = OFF_THE_WELCOME_Y});
        CHECK_FALSE(ui.text_field_focused());
    } else {
        REQUIRE(ui.focus("menu", "choose-folder"));
    }

    screen.follow_typing(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.box("menu", "use-hint"));
    CHECK(ui.box("menu", "choose-hint"));
    CHECK(screen.page() == MenuPage::WELCOME);
}

TEST_CASE("the Welcome page reads every value it names, whatever it shows", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = welcome_screen(ui);
    ui.update({.width = WIDE, .height = TALL});
    for (const wh::app::WelcomeShown& shown :
         {found_in_steam(), wh::app::WelcomeShown{},
          wh::app::WelcomeShown{
              .folder = std::filesystem::path("D:/Downloads"), .source = wh::app::FolderSource::CHOSEN, .check = {}}}) {
        wh::app::show_welcome(ui, shown);
        ui.update({.width = WIDE, .height = TALL});
    }

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
    CHECK(screen.page() == MenuPage::WELCOME);
}

TEST_CASE("the Local Game row and PLAY open Match setup on the scheme, and back goes to the Game page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"game:play"});
    CHECK(MenuScreen::focus(ui, "play-face"));
    CHECK(ui.apply(ENTER_DOWN));
    const std::vector<std::string> actions = ui.take_actions();
    CHECK(actions == std::vector<std::string>{"game:play"});

    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "scheme");

    // The Game tab stays lit, and its one page has no sections to go through.
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);
}

TEST_CASE("on Match setup Left and Right step the lit stepper going round, and Up and Down go along them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    // What a key asks of the lit stepper, carried out.
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            // The scheme steps through the built-ins, as with no game folder.
            if (screen.apply_action(action, ui) == ScreenRequest::STEP_SCHEME) {
                CHECK(screen.step_scheme(wh::assets::test::made_builtin_schemes(), {}, ui).empty());
            }
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };

    CHECK(key(Key::LEFT) == std::vector<std::string>{"scheme:pick:down"});
    CHECK(screen.choices().scheme.name() == "Beginner");
    CHECK(key(Key::LEFT) == std::vector<std::string>{"scheme:pick:down"});
    CHECK(screen.choices().scheme.name() == "Blast Zone");
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"scheme:pick:up"});
    // Enter on the scheme asks nothing yet, so it doesn't drop the quick
    // options stepped, and sounds refused.
    std::ignore = ui.take_sounds();
    CHECK(key(Key::RETURN).empty());
    CHECK(ui.take_sounds() == std::vector{wh::ui::Sound::REFUSED});
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"scheme:pick:up"});
    CHECK(screen.choices().scheme.name() == "Intermediate");
    CHECK(MenuScreen::focused(ui) == "scheme");

    using wh::match_setup::QuickOption;
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "turn-time");
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"scheme:turn-time:up"});
    CHECK(screen.choices().scheme.quick_option(QuickOption::TURN_TIME) == 60);
    CHECK(MenuScreen::focused(ui) == "turn-time");

    // Down to the last stepper, which goes round from On to Off.
    for (const char* next : {"round-time", "wins", "worm-select", "worm-energy", "placing-worms"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == next);
    }

    // Under them Weapons, then All rules, then SAVE AS beside DELETE, and
    // nothing under them.
    for (const char* next : {"weapons", "all-rules", "save-scheme", "save-scheme"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == next);
    }

    for (const auto& [way, next] : std::vector<std::pair<Key, const char*>>{{Key::LEFT, "save-scheme"},
                                                                            {Key::RIGHT, "delete-scheme"},
                                                                            {Key::DOWN, "delete-scheme"},
                                                                            {Key::LEFT, "save-scheme"},
                                                                            {Key::RIGHT, "delete-scheme"},
                                                                            {Key::UP, "all-rules"}}) {
        CHECK(key(way).empty());
        CHECK(MenuScreen::focused(ui) == next);
    }

    for (const char* next : {"weapons", "placing-worms"}) {
        CHECK(key(Key::UP).empty());
        CHECK(MenuScreen::focused(ui) == next);
    }

    CHECK(key(Key::RIGHT) == std::vector<std::string>{"scheme:placing-worms:up"});
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"scheme:placing-worms:up"});
    CHECK(screen.choices().scheme.quick_option(QuickOption::PLACING_WORMS) ==
          wh::game::MatchScheme(wh::assets::test::made_builtin_schemes()).quick_option(QuickOption::PLACING_WORMS));

    // Up from the scheme is the Game tab, and down from it the scheme again.
    for (int step = 0; step < 6; ++step) {
        CHECK(key(Key::UP).empty());
    }

    CHECK(MenuScreen::focused(ui) == "scheme");
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "scheme");
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
}

TEST_CASE(
    "on a short Match setup Weapons and All rules sit side by side, SAVE AS and DELETE in the head, the ways "
    "between them named",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // 520dp tall and shorter puts them side by side; 640dp wide shows the
    // Scheme window alone.
    constexpr int NARROW = 640;
    const int height = GENERATE(480, 520);
    CAPTURE(height);
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    const auto update = [&ui, height] { ui.update({.width = NARROW, .height = height}); };
    const auto key = [&ui, &update](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        update();
        return MenuScreen::focused(ui);
    };
    update();
    CHECK(MenuScreen::focus(ui, "placing-worms"));
    update();
    CHECK(key(Key::DOWN) == "weapons");
    CHECK(key(Key::DOWN) == "weapons");
    CHECK(key(Key::LEFT) == "weapons");
    CHECK(key(Key::RIGHT) == "all-rules");
    CHECK(key(Key::RIGHT) == "all-rules");
    CHECK(key(Key::DOWN) == "all-rules");
    CHECK(key(Key::LEFT) == "weapons");
    CHECK(key(Key::RIGHT) == "all-rules");
    CHECK(key(Key::UP) == "placing-worms");
    CHECK(key(Key::DOWN) == "weapons");
    CHECK(key(Key::UP) == "placing-worms");

    // SAVE AS and DELETE sit in the window's head: Up from the scheme goes
    // to them, Down from them to the scheme, and Up to the Game tab.
    CHECK(MenuScreen::focus(ui, "scheme"));
    update();
    CHECK(key(Key::UP) == "save-scheme");
    CHECK(key(Key::RIGHT) == "delete-scheme");
    CHECK(key(Key::DOWN) == "scheme");
    CHECK(key(Key::UP) == "save-scheme");
    CHECK(key(Key::UP) == "tab-game");

    // At 480dp the two rows end inside the Scheme window, over its bottom
    // edge: a click under them is on the window, not on a row.
    constexpr int SHORTEST = 480;
    constexpr float ON_ALL_RULES_X = 450.0F;
    constexpr float ON_SHORT_ROWS_Y = 395.0F;
    constexpr float UNDER_SHORT_ROWS_Y = 412.0F;
    if (height == SHORTEST) {
        CHECK(click(ui, ON_ALL_RULES_X, ON_SHORT_ROWS_Y) == std::vector<std::string>{"match:rules"});
        CHECK(click(ui, ON_ALL_RULES_X, UNDER_SHORT_ROWS_Y).empty());
    }
}

TEST_CASE("a click on a Match setup stepper's arrows steps it either way", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(click(ui, ON_LEFT_ARROW_X, ON_TURN_TIME_Y) == std::vector<std::string>{"scheme:turn-time:down"});
    CHECK(click(ui, ON_RIGHT_ARROW_X, ON_TURN_TIME_Y) == std::vector<std::string>{"scheme:turn-time:up"});
    CHECK(click(ui, ON_STEP_VALUE_X, ON_TURN_TIME_Y) == std::vector<std::string>{"scheme:turn-time:up"});
    // A wide window shows the Map window beside them.
    CHECK(click(ui, ON_NEW_MAP_X, ON_NEW_MAP_Y) == std::vector<std::string>{"map:new"});
}

TEST_CASE("the scheme's stepper goes on past the built-ins through the player's files the app read", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    const std::vector<wh::game::UserScheme> files{
        {.file = "Broken", .scheme = std::unexpected(std::string("it is cut short"))},
        {.file = "Mine",
         .scheme = wh::game::MatchScheme::from_file("Mine", wh::assets::test::made_builtin_schemes().load(3).bytes)},
    };
    const auto step = [&](std::string_view action) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::STEP_SCHEME);
        return screen.step_scheme(wh::assets::test::made_builtin_schemes(), files, ui);
    };
    // The scheme's stepper as the page draws it now.
    const auto stepper = [&] { return drawn_box(window, ui, "scheme"); };

    CHECK(step("scheme:pick:down").empty());
    CHECK(screen.choices().scheme.name() == "Beginner");
    const auto beginner = stepper();
    CHECK(step("scheme:pick:down").empty());
    CHECK(screen.choices().scheme.name() == "Mine");
    CHECK(screen.choices().scheme.file() == "Mine");
    const auto mine = stepper();
    CHECK(step("scheme:pick:down") == std::vector<std::string>{"Broken"});
    CHECK(screen.choices().scheme.name() == "Blast Zone");
    const auto blast_zone = stepper();
    CHECK(step("scheme:pick:up") == std::vector<std::string>{"Broken"});
    CHECK((stepper() == mine));
    CHECK(step("scheme:pick:up").empty());
    CHECK(screen.choices().scheme.name() == "Beginner");

    // The page shows each step's scheme: the stepper is drawn anew for each,
    // and alike for the same one. Whole lines aren't for a failure's report.
    CHECK((stepper() == beginner));
    CHECK((beginner != mine));
    CHECK((mine != blast_zone));
    CHECK((blast_zone != beginner));
}

TEST_CASE("Match setup reads every value it names, whichever stepper is lit, and starts on the scheme it was given",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:pick:up", ui) == ScreenRequest::STEP_SCHEME);
    CHECK(screen.step_scheme(wh::assets::test::made_builtin_schemes(), {}, ui).empty());
    ui.update({.width = WIDE, .height = TALL});
    for (const char* id : {"new-map", "scheme", "turn-time", "round-time", "wins", "worm-select", "worm-energy",
                           "placing-worms", "all-rules"}) {
        CHECK(MenuScreen::focus(ui, id));
        ui.update({.width = WIDE, .height = TALL});
    }

    // A menu made with a scheme starts on it, and one made without on
    // Intermediate.
    MenuScreen second = must(MenuScreen::create(ui, {.folder = must(base_folder()), .choices = screen.choices()}));
    CHECK(second.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    MenuScreen third = must(MenuScreen::create(ui, {.folder = must(base_folder())}));
    CHECK(third.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
    CHECK(screen.choices().scheme.name() == "Pro");
    CHECK(second.choices().scheme.name() == "Pro");
    CHECK(third.choices().scheme.name() == "Intermediate");
}

namespace {

// Saved teams named "1-UP" and on, with worms named "Worm 1" and on.
std::vector<wh::assets::Team> saved_teams(std::size_t count) {
    std::vector<wh::assets::Team> saved(count);
    for (std::size_t place = 0; place < count; ++place) {
        saved[place].name = wh::assets::make_team_name(std::format("{}-UP", place + 1));
        for (std::size_t worm = 0; worm < wh::assets::TEAM_WORM_COUNT; ++worm) {
            saved[place].worm_names.at(worm) = wh::assets::make_team_name(std::format("Worm {}", worm + 1));
        }
    }

    return saved;
}

// `saved` listed as a store read from the file holds them, in slots 0 on.
void list_teams(MenuScreen& screen, std::expected<std::vector<wh::assets::Team>, std::string>&& saved,
                wh::rmlui::UI& ui, bool can_edit = true) {
    wh::game::TeamSlots slots;
    slots.read(saved ? saved->size() : 0);
    screen.list_saved_teams(std::move(saved), slots, ui, can_edit);
}

// The Team editor's team saved, the store then holding it at its place, or
// a new team at the lowest free slot's, as game::TeamStore saves it.
void save_edited(MenuScreen& screen, wh::rmlui::UI& ui) {
    std::vector<wh::assets::Team> saved = screen.saved_teams();
    wh::game::TeamSlots slots = screen.choices().slots;
    if (const auto& edit = screen.team_edit(); edit && edit->is_new()) {
        saved.insert(saved.begin() + static_cast<std::ptrdiff_t>(edit->place()), edit->team());
        slots.added();
    } else if (edit) {
        saved.at(edit->place()) = edit->team();
    }

    screen.team_saved(saved, slots, ui);
}

// The Team editor's team deleted from the store, as game::TeamStore does.
void delete_edited(MenuScreen& screen, wh::rmlui::UI& ui) {
    std::vector<wh::assets::Team> saved = screen.saved_teams();
    wh::game::TeamSlots slots = screen.choices().slots;
    const std::size_t place = screen.team_edit().value().place();
    saved.erase(saved.begin() + static_cast<std::ptrdiff_t>(place));
    slots.deleted(place);
    screen.team_deleted(saved, slots, ui);
}

}  // namespace

TEST_CASE("Add a team lists the saved teams, and Enter adds the lit one and goes back to it on Match setup", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    // What a key asks for, carried out.
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            std::ignore = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };

    // E goes to the Teams window, which has Add a team alone.
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.take_sounds() == std::vector{Sound::CLICK});
    CHECK(MenuScreen::focused(ui) == "add-team");
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"match:add-team"});
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");

    CHECK(key(Key::DOWN).empty());
    CHECK(key(Key::RETURN) == std::vector<std::string>{"saved:1"});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    REQUIRE(screen.choices().teams.teams().size() == 1);
    CHECK(screen.choices().teams.teams()[0].store_index == 1);
    CHECK(MenuScreen::focused(ui) == "team-0");

    // Again: the team in the match asks for nothing, and Escape goes back.
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "add-team");
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:add-team"});
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::DOWN).empty());
    CHECK(key(Key::RETURN).empty());
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().teams.teams().size() == 1);
    // Back on the button that opened it.
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "add-team");

    // Another game folder's saved teams take their places.
    screen.drop_teams();
    CHECK(screen.choices().teams.teams().empty());
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().teams.teams().empty());
}

TEST_CASE("Add a team and Your teams list no computer team, and a row is its team's place in the file", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            std::ignore = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };
    // The first and the third of four saved teams are the computer's.
    const auto with_computers = [] {
        std::vector<wh::assets::Team> saved = saved_teams(4);
        saved[0].cpu_level = 1;
        saved[2].cpu_level = wh::assets::MAX_CPU_LEVEL;
        return saved;
    };

    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, with_computers(), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-1");
    CHECK_FALSE(MenuScreen::focus(ui, "saved-0"));
    CHECK_FALSE(MenuScreen::focus(ui, "saved-2"));
    CHECK(MenuScreen::focused(ui) == "saved-1");
    // Up from the first row is Create a new team, as with no computer team,
    // and up from there the Game tab.
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "new-team");
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(MenuScreen::focus(ui, "saved-1"));
    ui.update({.width = WIDE, .height = TALL});

    // Y opens the Team editor on the lit team's place in the file.
    CHECK(key(Key::F5) == std::vector<std::string>{"editor:open"});
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().place() == 1);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-1");

    // Down goes past the computer team to the next one, which Enter adds.
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "saved-3");
    CHECK(key(Key::RETURN) == std::vector<std::string>{"saved:3"});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    REQUIRE(screen.choices().teams.teams().size() == 1);
    CHECK(screen.choices().teams.teams()[0].store_index == 3);

    // A computer team asked for by its place doesn't go in either.
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, with_computers(), ui);
    CHECK(screen.apply_action("saved:2", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(screen.choices().teams.teams().size() == 1);

    // A file of computer teams alone lights no row.
    std::vector<wh::assets::Team> computers = saved_teams(1);
    computers[0].cpu_level = 1;
    list_teams(screen, std::move(computers), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(MenuScreen::focused(ui).starts_with("saved-"));
    CHECK(logs.warnings().empty());
}

TEST_CASE("Add a team lights the first team not in the match yet, and Create a new team once every one is in",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    // Add a team opened again, with its rows as the file holds them, and
    // the row it lights.
    const auto opened_on = [&ui, &screen] {
        CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
        list_teams(screen, saved_teams(3), ui);
        ui.update({.width = WIDE, .height = TALL});
        return MenuScreen::focused(ui);
    };

    CHECK(opened_on() == "saved-0");
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    CHECK(opened_on() == "saved-1");
    CHECK(screen.apply_action("saved:2", ui) == ScreenRequest::NONE);
    CHECK(opened_on() == "saved-1");
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    REQUIRE(screen.choices().teams.teams().size() == 3);
    CHECK(opened_on() == "new-team");

    // Your teams, where no team is refused, lights its first.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    REQUIRE(screen.page() == MenuPage::GAME);
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    CHECK(screen.page() == MenuPage::TEAMS);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");
    CHECK(logs.warnings().empty());
}

namespace {

// On a window `width` by `height` with `count` teams in the match, the last
// team's row opened: the rows scroll to it, and the keys go into them and out
// of them.
void check_open_team_rows(int width, int height, std::size_t count) {
    constexpr std::size_t FULL = wh::match_setup::LIVE_TEAM_SLOTS;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    for (std::size_t place = 0; place < count; ++place) {
        CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
        list_teams(screen, saved_teams(FULL), ui);
        CHECK(screen.apply_action(std::format("saved:{}", place), ui) == ScreenRequest::NONE);
    }

    const auto update = [&ui, width, height] { ui.update({.width = width, .height = height}); };
    const auto key = [&ui, &update](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        update();
        return MenuScreen::focused(ui);
    };
    update();
    const std::string last = std::format("team-{}", count - 1);
    CHECK(MenuScreen::focus(ui, last));
    update();
    // As the app does as the focus goes there: the Teams window shows.
    screen.follow_lit_control("team", ui);
    CHECK(screen.apply_action(std::format("team:{}:open", count - 1), ui) == ScreenRequest::NONE);
    update();
    CHECK(MenuScreen::focused(ui) == "team-colour");

    // The Teams window ends above the footer, as the other windows do: just
    // above the footer the page shows as it does beside the window.
    const auto drawn =
        wh::testing::draw_offscreen(window.device, window.window, static_cast<std::uint32_t>(width),
                                    static_cast<std::uint32_t>(height), {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                    [&ui](const wh::sdl::CommandBuffer& buffer,
                                          const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });
    constexpr int ABOVE_FOOTER = 48;
    constexpr int MARGIN = 10;
    const auto gap = static_cast<std::uint32_t>(height - ABOVE_FOOTER);
    const auto beside = static_cast<std::uint32_t>(width > 900 ? width - MARGIN : MARGIN);
    const auto under = static_cast<std::uint32_t>(width > 900 ? width * 5 / 6 : width / 2);
    CHECK(drawn.at(under, gap) == drawn.at(beside, gap));

    // The opened row is in view: the pointer, down the Teams window, comes
    // onto it.
    const float across = static_cast<float>(under);
    bool pointed = false;
    for (int y = 0; y < height && !pointed; y += 4) {
        CHECK(ui.apply(PointerMoved{.x = across, .y = static_cast<float>(y)}));
        update();
        pointed = MenuScreen::focused(ui) == last;
    }

    CHECK(pointed);
    CHECK(ui.apply(PointerMoved{.x = 0.0F, .y = 0.0F}));
    CHECK(MenuScreen::focus(ui, "team-colour"));
    update();

    // Up from the steppers is the open row; down from the list's last
    // control, a row or Add a team, are the steppers again.
    CHECK(key(Key::UP) == last);
    if (count < FULL) {
        CHECK(key(Key::DOWN) == "add-team");
    }

    CHECK(key(Key::DOWN) == "team-colour");
    // Every other row still shows, to go to.
    for (std::size_t row = 0; row + 1 < count; ++row) {
        CHECK(MenuScreen::focus(ui, std::format("team-{}", row)));
    }

    update();
    if (width > 900) {
        // Left of the rows is the Scheme window.
        CHECK(key(Key::LEFT) == "scheme");
    } else {
        // Down from a tab is the first row, the Teams window shown.
        CHECK(MenuScreen::focus(ui, "tab-game"));
        update();
        CHECK(key(Key::DOWN) == "team-0");
    }

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

}  // namespace

// 480dp and 720dp are short: the open team's steppers leave the rows less
// room. 640dp is narrow, the Teams window alone; 1280dp wide. A test a
// window and a count of teams, each quick.
TEST_CASE("on a short narrow window an open team's rows scroll to it, and the keys go into them and out of them",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_open_team_rows(640, 480, 3);
}

TEST_CASE("on a short narrow window a full match's open team's rows scroll to it, and the keys go into them and out",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_open_team_rows(640, 480, wh::match_setup::LIVE_TEAM_SLOTS);
}

TEST_CASE("on a short wide window an open team's rows scroll to it, and the keys go into them and out of them",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_open_team_rows(WIDE, TALL, 3);
}

TEST_CASE("on a short wide window a full match's open team's rows scroll to it, and the keys go into them and out",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    check_open_team_rows(WIDE, TALL, wh::match_setup::LIVE_TEAM_SLOTS);
}

TEST_CASE("on Match setup a team's row shows its steppers, which change it, and its button takes it out", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    for (const char* place : {"saved:0", "saved:2"}) {
        CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
        list_teams(screen, saved_teams(3), ui);
        CHECK(screen.apply_action(place, ui) == ScreenRequest::NONE);
    }

    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "team-1");
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            std::ignore = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };
    const auto team = [&screen] { return screen.choices().teams.teams()[1]; };

    CHECK(key(Key::RETURN) == std::vector<std::string>{"team:1:open"});
    CHECK(MenuScreen::focused(ui) == "team-colour");
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"team:colour:up"});
    CHECK(team().alliance == 2);
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "team-worms");
    CHECK(key(Key::LEFT) == std::vector<std::string>{"team:worms:down"});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"team:worms:down"});
    CHECK(team().worm_count == 1);
    // At one worm Left asks for nothing.
    CHECK(key(Key::LEFT).empty());
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "team-handicap");
    CHECK(key(Key::LEFT) == std::vector<std::string>{"team:handicap:down"});
    CHECK(team().handicap == -1);

    // Up to the row, whose press puts the steppers away, and back.
    for (int up = 0; up < 3; ++up) {
        CHECK(key(Key::UP).empty());
    }

    CHECK(MenuScreen::focused(ui) == "team-1");
    CHECK(key(Key::RETURN) == std::vector<std::string>{"team:1:open"});
    CHECK(MenuScreen::focused(ui) == "team-1");
    CHECK(key(Key::RETURN) == std::vector<std::string>{"team:1:open"});
    for (int down = 0; down < 3; ++down) {
        CHECK(key(Key::DOWN).empty());
    }

    CHECK(MenuScreen::focused(ui) == "team-remove");
    CHECK(key(Key::RETURN) == std::vector<std::string>{"team:remove"});
    REQUIRE(screen.choices().teams.teams().size() == 1);
    CHECK(MenuScreen::focused(ui) == "team-0");

    // The last one out leaves Add a team lit. Steps with no team open do
    // nothing.
    CHECK(screen.apply_action("team:colour:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("team:7:open", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("team:0:open", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("team:remove", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.choices().teams.teams().empty());
    CHECK(MenuScreen::focused(ui) == "add-team");
    CHECK(screen.apply_action("saved:9", ui) == ScreenRequest::NONE);
}

TEST_CASE("New random map asks the app for a map on Match setup only, and the seed it rolls is the match's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK_FALSE(screen.choices().map.has_value());
    CHECK(screen.apply_action("map:new", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("map:new", ui) == ScreenRequest::NEW_MAP);

    constexpr std::uint32_t SEED = 0xC0FFEE;
    screen.new_map(SEED, ui);
    CHECK(screen.choices().map == wh::game::seeded_map(SEED));
    // The next menu starts on the same map.
    const MenuScreen next = must(MenuScreen::create(ui, {.folder = must(base_folder()), .choices = screen.choices()}));
    CHECK(next.choices().map == wh::game::seeded_map(SEED));
}

TEST_CASE("Map library lists the game's own maps, and a row chosen is the match's map with the seed its card showed",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    constexpr std::uint32_t SEED = 0xC0FFEE;
    constexpr std::uint32_t OTHER_SEED = 0xBADF00D;
    constexpr std::uint32_t THIRD_SEED = 0x5EED;
    // Off the Map library, its rows ask nothing and light nothing.
    CHECK(screen.apply_action("library:0", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.library_seed_wanted(0).has_value());
    screen.light_library_map(0, SEED);
    CHECK_FALSE(screen.library_lit().has_value());
    CHECK_FALSE(screen.library_pick_seed_wanted().has_value());
    screen.choose_library_map(SEED, ui);
    CHECK(screen.page() == MenuPage::GAME);
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    screen.new_map(SEED, ui);
    ui.update({.width = WIDE, .height = TALL});
    const auto key = [&ui](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        ui.update({.width = WIDE, .height = TALL});
        return ui.take_actions();
    };

    // It opens on its first map, A to Z.
    const std::vector<std::string_view> maps = wh::game::library_maps();
    CHECK(MenuScreen::focus(ui, "map-library"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:map-library"});
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MAP_LIBRARY);
    CHECK(MenuScreen::focused(ui) == "library-0");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "library-1");

    // A row lit wants a seed, and with none is not lit; with the seed the
    // app picked it shows its map, keeps it, and wants no other.
    CHECK(screen.library_seed_wanted(1) == maps[1]);
    CHECK_FALSE(screen.library_seed_wanted(maps.size()).has_value());
    screen.light_library_map(1, std::nullopt);
    CHECK_FALSE(screen.library_lit().has_value());
    screen.light_library_map(1, SEED);
    const wh::game::LibraryMap lit{.name = std::string(maps[1]), .seed = SEED};
    CHECK(screen.library_lit() == lit);
    CHECK_FALSE(screen.library_seed_wanted(1).has_value());
    screen.light_library_map(1, OTHER_SEED);
    CHECK(screen.library_lit() == lit);
    CHECK(screen.apply_action(std::format("library:{}", maps.size()), ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.library_pick().has_value());

    // Chosen, the map is the match's as its card showed it, and Match setup
    // is back on Map library.
    CHECK(key(Key::RETURN) == std::vector<std::string>{"library:1"});
    CHECK(screen.apply_action("library:1", ui) == ScreenRequest::PICK_LIBRARY_MAP);
    CHECK(screen.library_pick() == maps[1]);
    CHECK_FALSE(screen.library_pick_seed_wanted().has_value());
    screen.choose_library_map(std::nullopt, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(screen.library_pick().has_value());
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().map == wh::game::MatchMapSource(lit));
    CHECK(MenuScreen::focused(ui) == "map-library");
    CHECK_FALSE(screen.library_lit().has_value());

    // Opened again, it is on the match's map, which keeps its own seed.
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "library-1");
    CHECK_FALSE(screen.library_seed_wanted(1).has_value());
    screen.light_library_map(1, std::nullopt);
    CHECK(screen.library_lit() == lit);

    // Chosen again, it is picked in full, on a new seed, as WA.exe's Match
    // setup picks the entry its list shows already.
    CHECK(screen.apply_action("library:1", ui) == ScreenRequest::PICK_LIBRARY_MAP);
    CHECK(screen.library_pick_seed_wanted() == maps[1]);
    screen.choose_library_map(THIRD_SEED, ui);
    CHECK(screen.choices().map ==
          wh::game::MatchMapSource(wh::game::LibraryMap{.name = std::string(maps[1]), .seed = THIRD_SEED}));
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    // A row chosen before it was lit takes the seed the app picks then, and
    // without one is not chosen.
    CHECK(screen.apply_action("library:2", ui) == ScreenRequest::PICK_LIBRARY_MAP);
    CHECK(screen.library_pick_seed_wanted() == maps[2]);
    screen.choose_library_map(std::nullopt, ui);
    CHECK_FALSE(screen.library_pick().has_value());
    CHECK(screen.page() == MenuPage::MAP_LIBRARY);
    CHECK(screen.choices().map ==
          wh::game::MatchMapSource(wh::game::LibraryMap{.name = std::string(maps[1]), .seed = THIRD_SEED}));
    CHECK(screen.apply_action("library:2", ui) == ScreenRequest::PICK_LIBRARY_MAP);
    screen.choose_library_map(OTHER_SEED, ui);
    CHECK(screen.choices().map ==
          wh::game::MatchMapSource(wh::game::LibraryMap{.name = std::string(maps[2]), .seed = OTHER_SEED}));

    // Back leaves the match's map as it was.
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "library-2");
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "map-library");
    CHECK(screen.choices().map ==
          wh::game::MatchMapSource(wh::game::LibraryMap{.name = std::string(maps[2]), .seed = OTHER_SEED}));

    // Match setup says the map is the library's.
    constexpr std::string_view SAID = "Match setup's map is: ";
    const auto said = std::ranges::find_last_if(
        logs.logged(), [SAID](const wh::testing::Logged& entry) { return entry.text.starts_with(SAID); });
    REQUIRE_FALSE(said.empty());
    CHECK(said.front().text.substr(SAID.size()) == "Library map");
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("Map editor opens on the match's map, whose steppers change it, and USE THIS MAP makes it the match's",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("mapedit:theme:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.map_edit().has_value());
    constexpr std::uint32_t SEED = 0xC0FFEE;
    screen.new_map(SEED, ui);
    ui.update({.width = WIDE, .height = TALL});
    // What a key asks of the page, carried out, and what the last action
    // asked of the app.
    ScreenRequest asked = ScreenRequest::NONE;
    const auto key = [&ui, &screen, &asked](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        asked = ScreenRequest::NONE;
        for (const std::string& action : actions) {
            asked = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };

    CHECK(MenuScreen::focus(ui, "map-editor"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:map-editor"});
    CHECK(screen.page() == MenuPage::MAP_EDITOR);
    REQUIRE(screen.map_edit().has_value());
    const wh::game::MapEdit opened(wh::game::seeded_map(SEED));
    CHECK(screen.map_edit().value() == opened);
    CHECK(MenuScreen::focused(ui) == "map-shape");

    // The shape's steps and Enter ask the app for a new map's seeds, of the
    // shape stepped to or the same one.
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"mapedit:shape:up"});
    CHECK(asked == ScreenRequest::ROLL_MAP);
    screen.roll_map(1, 2, ui);
    CHECK(screen.map_edit().value().shape() == (opened.shape() + 1) % wh::game::MAP_SHAPES);
    CHECK(screen.map_edit().value().map().seed == 1);
    CHECK(screen.map_edit().value().map().object_seed == 2);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"mapedit:roll"});
    CHECK(asked == ScreenRequest::ROLL_MAP);
    screen.roll_map(3, 4, ui);
    CHECK(screen.map_edit().value().shape() == (opened.shape() + 1) % wh::game::MAP_SHAPES);
    CHECK(screen.map_edit().value().map().seed == 3);

    // Down goes along the steppers, New objects and USE THIS MAP, and no
    // further; up from the shape is the Game tab.
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "map-shape");
    CHECK(key(Key::DOWN).empty());
    const std::uint32_t theme = screen.map_edit().value().map().terrain().index;
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"mapedit:theme:up"});
    CHECK(asked == ScreenRequest::NONE);
    CHECK(screen.map_edit().value().map().terrain().index == theme + 1);
    for (const std::string_view id :
         {"map-bridges", "map-objects", "map-border", "new-objects", "use-map", "use-map"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == id);
    }

    CHECK(key(Key::UP).empty());
    const std::uint32_t object_seed = screen.map_edit().value().map().object_seed;
    CHECK(key(Key::RETURN) == std::vector<std::string>{"mapedit:reseed"});
    CHECK(screen.map_edit().value().map().object_seed != object_seed);

    // Back leaves the match's map as it was, on Map editor.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK_FALSE(screen.map_edit().has_value());
    CHECK(screen.choices().map == wh::game::seeded_map(SEED));
    CHECK(MenuScreen::focused(ui) == "map-editor");

    // USE THIS MAP makes the map the match's, and goes back.
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:map-editor"});
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"mapedit:shape:up"});
    screen.roll_map(5, 6, ui);
    const wh::assets::MapHeader made = screen.map_edit().value().map();
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().map == wh::game::MatchMapSource(made));
    CHECK(MenuScreen::focused(ui) == "map-editor");
    // Opened again, the editor starts on it.
    CHECK(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
    CHECK(screen.map_edit().value().map() == made);
    // Rolled with no editor, nothing changes.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    screen.roll_map(7, 8, ui);
    CHECK(screen.choices().map == wh::game::MatchMapSource(made));

    // Match setup says the map is the editor's until New random map rolls
    // a random one.
    const auto map_is = [&logs] {
        constexpr std::string_view SAID = "Match setup's map is: ";
        const auto said = std::ranges::find_last_if(
            logs.logged(), [SAID](const wh::testing::Logged& entry) { return entry.text.starts_with(SAID); });
        return said.empty() ? std::string() : said.front().text.substr(SAID.size());
    };
    CHECK(map_is() == "Generated map");
    screen.new_map(SEED, ui);
    CHECK(screen.choices().map == wh::game::seeded_map(SEED));
    CHECK(map_is() == "Random map");

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("the Map editor's Shopper shapes wait for their land, and USE THIS MAP and Save wait with them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr std::uint32_t SEED = 7;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    screen.new_map(SEED, ui);
    const auto open_editor = [&] {
        CHECK(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
        REQUIRE(screen.map_edit().has_value());
    };
    const std::vector<std::uint8_t> land = wh::assets::ltri::encode(
        wh::assets::CLASSIC_MAP_WIDTH,
        std::vector<std::uint8_t>(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT, 1));
    // From an island's first shape, a step down is the last Shopper shape.
    std::uint32_t seed = 0;
    open_editor();
    while (screen.map_edit().value().shape() != wh::game::MAP_SHAPES - 1) {
        CHECK(screen.apply_action("mapedit:shape:down", ui) == ScreenRequest::ROLL_MAP);
        screen.roll_map(++seed, 2, ui);
    }

    REQUIRE(screen.map_edit().value().making().has_value());
    const auto wanted = screen.map_edit().value().making().value();

    // The land comes, and the map is the Shopper map with the objects stepped
    // meanwhile, used by the press that waited for it.
    CHECK(screen.apply_action("mapedit:objects:up", ui) == ScreenRequest::NONE);
    CHECK(screen.awaits_shopper_map(wanted));
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::MAP_EDITOR);
    CHECK(screen.shopper_map_made(wanted, land, ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    REQUIRE(screen.choices().map.has_value());
    const auto* used = std::get_if<wh::game::MapFile>(&screen.choices().map.value());
    REQUIRE(used != nullptr);
    CHECK(used->shopper == wh::shopper_map_generator::ShopperStyle::FLY);
    CHECK(wh::assets::read_thm(used->thm).value().header.objects_percent == 11);

    // Opened again, it is still that Shopper map. New map makes another of
    // its style, and one made for an earlier press isn't taken.
    open_editor();
    CHECK(screen.map_edit().value().shape() == wh::game::MAP_SHAPES - 1);
    CHECK(screen.map_edit().value().source() == screen.choices().map);
    CHECK(screen.apply_action("mapedit:roll", ui) == ScreenRequest::ROLL_MAP);
    screen.roll_map(100, 2, ui);
    const auto next = screen.map_edit().value().making();
    REQUIRE(next.has_value());
    CHECK_FALSE(screen.awaits_shopper_map(wanted));
    CHECK(screen.shopper_map_made(wanted, land, ui) == ScreenRequest::NONE);
    CHECK(screen.map_edit().value().making() == next);

    // Save waits too, and opens its window with the land. A press after it
    // takes its place.
    CHECK(screen.apply_action("mapfiles:save-as", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(screen.apply_action("mapedit:theme:up", ui) == ScreenRequest::NONE);
    CHECK(screen.shopper_map_made(next.value(), land, ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(screen.apply_action("mapedit:roll", ui) == ScreenRequest::ROLL_MAP);
    screen.roll_map(101, 2, ui);
    CHECK(screen.apply_action("mapfiles:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.shopper_map_made(screen.map_edit().value().making().value(), land, ui) == ScreenRequest::NONE);
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::SAVE);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));

    // With no land the map stays, and nothing that waited is done.
    CHECK(screen.apply_action("mapedit:roll", ui) == ScreenRequest::ROLL_MAP);
    const wh::game::MatchMapSource kept = screen.map_edit().value().source();
    screen.roll_map(102, 2, ui);
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    CHECK(screen.shopper_map_made(screen.map_edit().value().making().value(), std::nullopt, ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::MAP_EDITOR);
    CHECK(screen.map_edit().value().source() == kept);

    // Made once the editor is left, it goes nowhere.
    CHECK(screen.apply_action("mapedit:roll", ui) == ScreenRequest::ROLL_MAP);
    screen.roll_map(103, 2, ui);
    const auto late = screen.map_edit().value().making().value();
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK_FALSE(screen.awaits_shopper_map(late));
    CHECK(screen.shopper_map_made(late, land, ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.map_edit().has_value());
}

TEST_CASE("the Map editor's longest shape keeps to one line, and USE THIS MAP to its window, in a small window",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    screen.new_map(7, ui);
    CHECK(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
    constexpr std::int32_t PLATFORMS =
        wh::game::FIRST_SHOPPER_SHAPE + std::to_underlying(wh::shopper_map_generator::ShopperStyle::PLATFORMS);
    while (screen.map_edit().value().shape() != PLATFORMS) {
        CHECK(screen.apply_action("mapedit:shape:up", ui) == ScreenRequest::ROLL_MAP);
        screen.roll_map(1, 2, ui);
    }

    // The windows end 64 above the page's foot.
    constexpr int UNDER_WINDOWS = 64;
    const auto [width, height] =
        GENERATE(table<int, int>({{640, 480}, {800, 600}, {900, 500}, {901, 500}, {1024, 580}, {1280, 720}}));
    CAPTURE(width, height);
    ui.update({.width = width, .height = height});
    ui.update({.width = width, .height = height});
    CHECK(ui.box("menu", "map-shape").value().height == ui.box("menu", "map-theme").value().height);
    const wh::rmlui::PageBox use = ui.box("menu", "use-map").value();
    CHECK(use.top + use.height <= height - UNDER_WINDOWS);
}

TEST_CASE("Q and E go between Match setup's windows, which a narrow window shows one at a time", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(1), ui);
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    constexpr int NARROW = 640;
    constexpr int SHORT = 480;
    ui.update({.width = NARROW, .height = SHORT});
    CHECK(MenuScreen::focused(ui) == "team-0");

    for (const Key key : {Key::Q, Key::E, Key::Q}) {
        CHECK(screen.apply_input(KeyChanged{.key = key, .down = true}, ui));
        ui.update({.width = NARROW, .height = SHORT});
    }

    CHECK(MenuScreen::focused(ui) == "scheme");
    CHECK(screen.take_sounds() == std::vector(3, Sound::CLICK));
    // From the scheme Left steps it: the Teams window is hidden, not beside it.
    CHECK(ui.apply(KeyChanged{.key = Key::LEFT, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"scheme:pick:down"});
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_SECTION, .down = true}, ui));
    ui.update({.width = NARROW, .height = SHORT});
    CHECK(MenuScreen::focused(ui) == "team-0");
    // Up to the tabs and down again is the Teams window shown, not the
    // hidden scheme.
    for (const Key key : {Key::UP, Key::DOWN}) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        ui.update({.width = NARROW, .height = SHORT});
    }

    CHECK(MenuScreen::focused(ui) == "team-0");
    CHECK(ui.take_actions().empty());
    // Right of the Teams window, going round, is the Map window, shown in
    // their place, and the tabs lead down to it.
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    ui.update({.width = NARROW, .height = SHORT});
    CHECK(MenuScreen::focused(ui) == "new-map");
    // Down goes to Map library, then Map editor, and no further.
    for (const Key key : {Key::UP, Key::DOWN, Key::DOWN, Key::DOWN, Key::DOWN, Key::UP, Key::UP, Key::RETURN}) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        ui.update({.width = NARROW, .height = SHORT});
    }

    CHECK(MenuScreen::focused(ui) == "new-map");
    CHECK(ui.take_actions() == std::vector<std::string>{"map:new"});
    CHECK(screen.apply_action("map:new", ui) == ScreenRequest::NEW_MAP);
    for (const Key key : {Key::E, Key::E}) {
        CHECK(screen.apply_input(KeyChanged{.key = key, .down = true}, ui));
        ui.update({.width = NARROW, .height = SHORT});
    }

    CHECK(MenuScreen::focused(ui) == "team-0");
    // The open team's row and steppers fit the short window.
    CHECK(screen.apply_action("team:0:open", ui) == ScreenRequest::NONE);
    ui.update({.width = NARROW, .height = SHORT});
    CHECK(MenuScreen::focused(ui) == "team-colour");

    // A shown page with no window to go to keeps Q and E.
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    CHECK(screen.page() == MenuPage::ADD_TEAM);

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("START THE GAME, under the teams, and F5 anywhere on Match setup ask the app to start the match", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(1), ui);
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "team-0");

    // Down from the rows, past Add a team.
    for (const Key key : {Key::DOWN, Key::DOWN}) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        ui.update({.width = WIDE, .height = TALL});
    }

    CHECK(MenuScreen::focused(ui) == "start-match");
    CHECK(ui.apply(ENTER_DOWN));
    CHECK(ui.take_actions() == std::vector<std::string>{"match:start"});
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::START_MATCH);

    // F5, as a gamepad's Y, from the scheme too.
    CHECK(MenuScreen::focus(ui, "scheme"));
    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK(ui.take_actions() == std::vector<std::string>{"match:start"});

    // On a narrow window it is the Teams window's: right of it, going
    // round, is the Map window.
    constexpr int NARROW = 640;
    CHECK(MenuScreen::focus(ui, "start-match"));
    ui.update({.width = NARROW, .height = TALL});
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    ui.update({.width = NARROW, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "new-map");
}

TEST_CASE("a menu after a match played on Match setup opens there", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    static_cast<void>(must(menu_screen(ui, must(base_folder()))));
    const MenuScreen after =
        must(MenuScreen::create(ui, {.folder = must(base_folder()), .tab = MenuTab::GAME, .on_match_setup = true}));
    CHECK(after.page() == MenuPage::MATCH_SETUP);
    const MenuScreen replays =
        must(MenuScreen::create(ui, {.folder = must(base_folder()), .tab = MenuTab::REPLAYS, .on_match_setup = true}));
    CHECK(replays.page() == MenuPage::REPLAYS);
}

TEST_CASE("Match setup's windows are the title line's sections, the lit one's lit, and a click on one goes there",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(1), ui);
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);

    // The windows' names on the title line at 1280 by 720, left to right,
    // from the left of each to the left of the next.
    struct Named {
        std::string_view name;
        std::uint32_t left;
        std::uint32_t right;
        float x;
    };

    static constexpr std::array NAMES{Named{.name = "MAP", .left = 1040, .right = 1088, .x = 1061.0F},
                                      Named{.name = "SCHEME", .left = 1090, .right = 1158, .x = 1123.0F},
                                      Named{.name = "TEAMS", .left = 1160, .right = 1220, .x = 1191.0F}};
    constexpr std::uint32_t NAMES_TOP = 56;
    constexpr std::uint32_t NAMES_BOTTOM = 80;
    // The lit name is on cream, the others on the line's ink. As the app
    // does, the screen hears the lit control's focus-shows first.
    static constexpr wh::testing::Colour CREAM{0xFF, 0xF4, 0xDF, 0xFF};
    constexpr std::size_t LIT_PIXELS = 200;
    const auto lit_name = [&window, &ui, &screen] {
        for (const wh::rmlui::ShownText& shown : ui.take_shown()) {
            if (shown.name == "about") {
                screen.follow_lit_control(shown.text, ui);
            }
        }

        ui.update({.width = WIDE, .height = TALL});
        const wh::testing::Picture drawn = wh::testing::draw_offscreen(
            window.device, window.window, WIDE, TALL, {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
            [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
                ui.draw(buffer, frame);
            });
        std::vector<std::string_view> lit;
        for (const Named& named : NAMES) {
            std::size_t cream = 0;
            for (std::uint32_t y = NAMES_TOP; y < NAMES_BOTTOM; ++y) {
                for (std::uint32_t x = named.left; x < named.right; ++x) {
                    cream += drawn.at(x, y) == CREAM ? 1U : 0U;
                }
            }

            if (cream >= LIT_PIXELS) {
                lit.push_back(named.name);
            }
        }

        return lit;
    };
    using Lit = std::vector<std::string_view>;

    // The page lights the window of the control it lit: here the new
    // team's row.
    CHECK(MenuScreen::focused(ui) == "team-0");
    CHECK(lit_name() == Lit{"TEAMS"});
    for (const auto& [pressed, lit] : {std::pair{Key::E, "MAP"}, std::pair{Key::E, "SCHEME"}, std::pair{Key::Q, "MAP"},
                                       std::pair{Key::Q, "TEAMS"}}) {
        CHECK(screen.apply_input(KeyChanged{.key = pressed, .down = true}, ui));
        CHECK(lit_name() == Lit{lit});
    }

    // A click on a window's name sounds a click, and lights the window's
    // first control.
    std::ignore = ui.take_sounds();
    for (const auto& [named, first] :
         {std::pair{NAMES.at(1), "scheme"}, std::pair{NAMES.at(0), "new-map"}, std::pair{NAMES.at(2), "team-0"}}) {
        const std::vector<std::string> asked = click(ui, named.x, ON_TITLE_LINE_Y);
        REQUIRE(asked.size() == 1);
        CHECK(ui.take_sounds() == std::vector{Sound::CLICK});
        CHECK(screen.apply_action(asked.front(), ui) == ScreenRequest::NONE);
        CHECK(MenuScreen::focused(ui) == first);
        CHECK(lit_name() == Lit{named.name});
    }

    // The control lit another way lights its window's name.
    CHECK(MenuScreen::focus(ui, "placing-worms"));
    CHECK(lit_name() == Lit{"SCHEME"});
    CHECK(MenuScreen::focus(ui, "team-0"));
    CHECK(lit_name() == Lit{"TEAMS"});
    // Back on the Game tab, its lit control lights its window again.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    CHECK(lit_name() == Lit{"TEAMS"});
    // On another page, and on Match setup's way out, a window's name asks
    // nothing.
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    CHECK(screen.apply_action("match:window:scheme", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(lit_name().empty());

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("Right from New random map goes to the window beside it, and the window shown follows the lit control",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(1), ui);
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    // The control a key lit, as the app hears its focus-shows.
    const auto key = [&ui, &screen](Key pressed, int width, int height) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        for (const wh::rmlui::ShownText& shown : ui.take_shown()) {
            if (shown.name == "about") {
                screen.follow_lit_control(shown.text, ui);
            }
        }

        ui.update({.width = width, .height = height});
        return MenuScreen::focused(ui);
    };

    // Three windows side by side: Right goes to the scheme, and Left back.
    constexpr int MIDDLE = 1024;
    constexpr int MIDDLE_TALL = 768;
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "new-map");
    CHECK(key(Key::RIGHT, WIDE, TALL) == "scheme");
    CHECK(ui.take_actions().empty());
    CHECK(key(Key::LEFT, WIDE, TALL) == "scheme");
    CHECK(ui.take_actions() == std::vector<std::string>{"scheme:pick:down"});

    // The scheme lit, its window is the one a narrower window shows: there
    // Down goes along its rows.
    CHECK(key(Key::DOWN, MIDDLE, MIDDLE_TALL) == "turn-time");
    CHECK(key(Key::UP, MIDDLE, MIDDLE_TALL) == "scheme");

    // Map and Teams side by side: Right goes to the teams.
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    ui.update({.width = MIDDLE, .height = MIDDLE_TALL});
    REQUIRE(MenuScreen::focused(ui) == "new-map");
    CHECK(key(Key::RIGHT, MIDDLE, MIDDLE_TALL) == "add-team");
    // The teams lit, the scheme is back left of them, in the map's place.
    CHECK(key(Key::LEFT, MIDDLE, MIDDLE_TALL) == "turn-time");

    // Up from the map's row and Down again come back to it.
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "new-map");
    CHECK(key(Key::UP, WIDE, TALL) == "tab-game");
    CHECK(key(Key::DOWN, WIDE, TALL) == "new-map");
    CHECK(ui.take_actions().empty());

    // Another page's controls leave the classes as they are.
    screen.follow_lit_control("", ui);
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    screen.follow_lit_control("new-map", ui);

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("Add a team says why it lists no team", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    // An unreadable file lists nothing, not even Create a new team; with no
    // team saved, Create a new team is lit.
    list_teams(screen, std::unexpected("unreadable"), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui).empty());
    list_teams(screen, std::vector<wh::assets::Team>(), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "new-team");

    CHECK(logs.warnings().empty());
}

TEST_CASE("EDIT TEAMS opens Your teams, whose Team editor goes back to it, and it back to the Game page", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "edit-teams"));
    CHECK(ui.apply(KeyChanged{.key = Key::RETURN, .down = true}));
    const std::vector<std::string> pressed = ui.take_actions();
    CHECK(pressed == std::vector<std::string>{"game:teams"});
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    CHECK(screen.page() == MenuPage::TEAMS);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");

    // Enter on a row opens the Team editor on it; Escape goes back to the
    // row.
    CHECK(MenuScreen::focus(ui, "saved-2"));
    CHECK(ui.apply(KeyChanged{.key = Key::RETURN, .down = true}));
    for (const std::string& action : ui.take_actions()) {
        CHECK(action == "editor:open");
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().place() == 2);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::TEAMS);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-2");

    // A team saved goes back to its row too.
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::SAVE_TEAM);
    save_edited(screen, ui);
    CHECK(screen.page() == MenuPage::TEAMS);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-2");

    // Y (F5), Edit team, opens the lit row too, as on Add a team.
    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    const std::vector<std::string> extra = ui.take_actions();
    CHECK(extra == std::vector<std::string>{"editor:open"});
    for (const std::string& action : extra) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    CHECK(screen.team_edit().value().place() == 2);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});

    // A row adds no team to the match, and Escape goes back to EDIT TEAMS.
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().teams.teams().empty());
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::GAME);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "edit-teams");
    CHECK(logs.warnings().empty());
}

TEST_CASE("a team in the match can't be deleted, and Create a new team asks for nothing with 32 saved", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui);
    ui.update({.width = WIDE, .height = TALL});

    // 2-UP is in the match: its DELETE TEAM asks nothing.
    CHECK(MenuScreen::focus(ui, "saved-1"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    REQUIRE(screen.team_edit().has_value());
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "delete-team"));
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:delete-team", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "delete-team");

    // 1-UP isn't: its window asks, and while it does the editor's other
    // controls ask nothing.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "saved-0"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "team-delete-cancel");
    CHECK(screen.apply_action("editor:weapon:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::NONE);
    CHECK(screen.team_edit().value().team() == screen.team_edit().value().was());
    CHECK(screen.apply_action("editor:delete-cancel", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "delete-team");
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:delete-team", ui) == ScreenRequest::DELETE_TEAM);
    screen.team_kept(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "delete-team");
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);

    // A file of 32 teams has no room for another.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    list_teams(screen, saved_teams(wh::assets::MAX_STORED_TEAMS), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "new-team"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    screen.edit_new_team(wh::assets::Team(), ui);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(screen.team_edit().has_value());

    CHECK(logs.warnings().empty());
}

TEST_CASE("the Team editor shows the voice and fanfare its lists light, as it lists them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::game::TeamSound;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    std::vector<wh::assets::Team> saved = saved_teams(1);
    saved.front().fanfare = wh::assets::make_team_path("Gone");
    list_teams(screen, std::move(saved), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "saved-0"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    REQUIRE(screen.team_edit().has_value());
    const auto unlisted = drawn_box(window, ui, "fanfare");

    // The fanfare not listed gives way to the only one there is, which the
    // page shows at once, as a step onto it shows it.
    screen.list_team_sounds({TeamSound{.name = "English", .built_in = true}},
                            {TeamSound{.name = "Tune", .built_in = false}}, ui);
    const auto listed = drawn_box(window, ui, "fanfare");
    CHECK(screen.apply_action("editor:fanfare:up", ui) == ScreenRequest::NONE);
    REQUIRE(wh::assets::team_text(screen.team_edit().value().team().fanfare) == "Tune");
    const auto stepped = drawn_box(window, ui, "fanfare");
    CHECK((listed == stepped));
    CHECK((listed != unlisted));
    CHECK(logs.warnings().empty());
}

TEST_CASE("the Team editor's sample plays once its voice or fanfare stepper stands still", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    using wh::game::TeamSample;
    using wh::game::TeamSound;
    constexpr std::uint64_t STILL = MenuScreen::SAMPLE_DELAY_MS;
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(1), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "saved-0"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    REQUIRE(screen.team_edit().has_value());
    screen.list_team_sounds(
        {TeamSound{.name = "English", .built_in = true}, TeamSound{.name = "Mine", .built_in = false}},
        {TeamSound{.name = "Simple", .built_in = true}}, ui);
    // Opening and listing play nothing.
    screen.advance(0);
    screen.advance(STILL);
    CHECK_FALSE(screen.take_sample_due());

    // A step's sample waits for the stepper to stand still.
    CHECK(screen.apply_action("editor:voice:up", ui) == ScreenRequest::NONE);
    screen.advance(1000);
    CHECK_FALSE(screen.take_sample_due());
    // Another step before then starts the wait again.
    CHECK(screen.apply_action("editor:voice:up", ui) == ScreenRequest::NONE);
    screen.advance(1000 + STILL - 1);
    screen.advance(1000 + STILL);
    CHECK_FALSE(screen.take_sample_due());
    screen.advance(1000 + (2 * STILL) - 1);
    CHECK(screen.take_sample_due() == TeamSample::VOICE);
    CHECK_FALSE(screen.take_sample_due());

    // The fanfare's one listed: its step lights nothing else, and asks none.
    CHECK(screen.apply_action("editor:fanfare:up", ui) == ScreenRequest::NONE);
    screen.advance(5000);
    screen.advance(5000 + STILL);
    CHECK_FALSE(screen.take_sample_due());
    // A step that lights nothing else leaves the sample asked before it.
    CHECK(screen.apply_action("editor:voice:down", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:fanfare:up", ui) == ScreenRequest::NONE);
    screen.advance(6000);
    screen.advance(6000 + STILL);
    CHECK(screen.take_sample_due() == TeamSample::VOICE);

    // With another fanfare listed, the fanfare's step asks its sample.
    screen.list_team_sounds(
        {TeamSound{.name = "English", .built_in = true}},
        {TeamSound{.name = "Simple", .built_in = true}, TeamSound{.name = "Brazil", .built_in = false}}, ui);
    screen.advance(6500);
    screen.advance(6500 + STILL);
    CHECK_FALSE(screen.take_sample_due());
    CHECK(screen.apply_action("editor:fanfare:up", ui) == ScreenRequest::NONE);
    screen.advance(6600);
    screen.advance(6600 + STILL);
    CHECK(screen.take_sample_due() == TeamSample::FANFARE);

    // Closing the editor drops a sample asked for.
    CHECK(screen.apply_action("editor:voice:up", ui) == ScreenRequest::NONE);
    screen.advance(7000);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK_FALSE(screen.team_edit().has_value());
    screen.advance(7000 + STILL);
    CHECK_FALSE(screen.take_sample_due());
    CHECK(logs.warnings().empty());
}

TEST_CASE("a new team goes back to Create a new team unsaved, and saved to its row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "new-team"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NEW_TEAM);
    screen.edit_new_team(wh::assets::Team(), ui);
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().is_new());
    ui.update({.width = WIDE, .height = TALL});
    // A new team has no DELETE TEAM.
    CHECK_FALSE(ui.box("menu", "delete-team").has_value());
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::TEAMS);
    CHECK(MenuScreen::focused(ui) == "new-team");

    // Saved, it is the list's last row.
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NEW_TEAM);
    screen.edit_new_team(saved_teams(1).front(), ui);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::SAVE_TEAM);
    save_edited(screen, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::TEAMS);
    CHECK(screen.saved_teams().size() == 4);
    CHECK(MenuScreen::focused(ui) == "saved-3");

    // A team deleted gives its row's place to the next.
    CHECK(MenuScreen::focus(ui, "saved-1"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:delete-team", ui) == ScreenRequest::DELETE_TEAM);
    delete_edited(screen, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::TEAMS);
    CHECK(screen.saved_teams().size() == 3);
    CHECK(MenuScreen::focused(ui) == "saved-1");
    CHECK(screen.choices().slots.slot(1) == 2);

    // Match setup names a team by its slot, not its place.
    // Listed again as the app's store holds them, in the slots they have.
    const auto list_again = [&screen, &ui] {
        const wh::game::TeamSlots slots = screen.choices().slots;
        screen.list_saved_teams(std::vector<wh::assets::Team>(screen.saved_teams().begin(), screen.saved_teams().end()),
                                slots, ui);
    };
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_again();
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    REQUIRE(screen.choices().teams.teams().size() == 1);
    CHECK(screen.choices().teams.teams().front().store_index == 2);

    // A new team takes slot 1, which the delete freed, at the second place.
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_again();
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "new-team"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NEW_TEAM);
    screen.edit_new_team(saved_teams(1).front(), ui);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().place() == 1);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::SAVE_TEAM);
    save_edited(screen, ui);
    CHECK(screen.saved_teams().size() == 4);
    CHECK(screen.choices().slots.slot(1) == 1);
    CHECK(screen.choices().slots.slot(2) == 2);
    CHECK(screen.choices().slots.slot(3) == 3);
    CHECK(screen.choices().slots.new_place() == std::size_t{4});

    CHECK(logs.warnings().empty());
}

TEST_CASE("Your teams shows a saved team's points and figures where they belong, without a word to the log", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    // RmlUi logs a warning for a name the page reads that the row doesn't
    // hold, so a misspelt field fails here.
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    std::vector<wh::assets::Team> saved = saved_teams(2);
    using wh::assets::TeamStatistic;
    saved.at(1).statistics.at(std::to_underlying(TeamStatistic::GAMES_WON)) = {.multiplayer = 12, .deathmatch = 1};
    saved.at(1).statistics.at(std::to_underlying(TeamStatistic::KILLS)) = {.multiplayer = 58, .deathmatch = 4};
    list_teams(screen, saved, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "saved-1"));
    ui.update({.width = WIDE, .height = TALL});
    // The row's points, and the card's figures each over its name: the
    // figures add the multiplayer and deathmatch columns, as WA's team info
    // does, and the points take the multiplayer column alone.
    const std::string row = shown_words(ui, "menu", "saved-1").value_or("");
    CHECK(row.ends_with(" 304 pts"));
    CHECK_THAT(shown_words(ui, "menu", "teams-card").value_or(""),
               ContainsSubstring("MATCHES PLAYED 13 Won 0 Drawn 0 Lost 62 Kills 0 Team kills Points 304"));

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("Y on Add a team opens the Team editor on the lit team, whose fields and steppers change it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    // Nothing to edit off Add a team.
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            std::ignore = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };

    // Steps with no team in the editor do nothing.
    CHECK(screen.apply_action("editor:weapon:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.team_edit().has_value());

    CHECK(key(Key::DOWN).empty());
    CHECK(key(Key::F5) == std::vector<std::string>{"editor:open"});
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().place() == 1);
    CHECK(MenuScreen::focused(ui) == "name-0");

    // What is typed in is the team's name.
    CHECK(ui.apply(wh::ui::TextTyped{.text = "X"}));
    const std::vector<std::string> typed = ui.take_actions();
    CHECK(typed == std::vector<std::string>{"editor:name-0:2-UPX"});
    for (const std::string& action : typed) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    CHECK(screen.team_edit().value().name(0) == "2-UPX");
    CHECK(wh::assets::team_text(screen.team_edit().value().team().name) == "2-UPX");

    // Down each column of names, then through the Team window, which has no
    // Played by: WORMHEAD makes no computer team.
    for (const char* name : {"name-1", "name-2", "name-3", "name-4", "weapon"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == name);
    }

    CHECK(key(Key::RIGHT) == std::vector<std::string>{"editor:weapon:up"});
    CHECK(screen.team_edit().value().team().team_weapon == wh::assets::TeamWeapon::MOLE_BOMB);
    CHECK(key(Key::LEFT) == std::vector<std::string>{"editor:weapon:down"});
    CHECK(screen.team_edit().value().team().team_weapon == wh::assets::TeamWeapon::FLAME_THROWER);
    CHECK(screen.team_edit().value().team().cpu_level == 0);
    for (const char* control : {"grave", "voice", "fanfare", "save-team", "save-team"}) {
        std::ignore = key(Key::DOWN);
        CHECK(MenuScreen::focused(ui) == control);
    }

    for (const char* control : {"fanfare", "voice", "grave", "weapon"}) {
        CHECK(key(Key::UP).empty());
        CHECK(MenuScreen::focused(ui) == control);
    }

    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");

    // The second column goes down to the Team window too. Edit team there
    // opens nothing more.
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    CHECK(screen.team_edit().value().place() == 1);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "name-5"));
    // Right from the end of a name there goes to Special weapon.
    CHECK(key(Key::RIGHT).empty());
    CHECK(MenuScreen::focused(ui) == "weapon");
    CHECK(MenuScreen::focus(ui, "name-5"));
    for (const char* name : {"name-6", "name-7", "name-8", "weapon"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == name);
    }

    // Escape goes back from a field, and the edit isn't saved.
    CHECK(MenuScreen::focus(ui, "name-2"));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(screen.team_edit().has_value());
    CHECK(screen.apply_action("editor:weapon:up", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-1");

    // With the pointer gone from the row it lit, Edit team opens that team.
    CHECK(ui.apply(wh::ui::PointerMoved{.x = ON_ROWS_X, .y = ON_THIRD_SAVED_Y}));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-2");
    CHECK(ui.apply(wh::ui::PointerMoved{.x = OFF_THE_ROWS_X, .y = ON_TITLE_LINE_Y}));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui).empty());
    const std::vector<std::string> edit = click(ui, ON_EDIT_TEAM_X, ON_FOOT_Y);
    CHECK(edit == std::vector<std::string>{"editor:open"});
    for (const std::string& action : edit) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    CHECK(screen.team_edit().value().place() == 2);

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("SAVE TEAM asks the app to save the team, but not while a name can't be saved", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui);
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "saved-1"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    CHECK(screen.apply_action("editor:name-0:", ui) == ScreenRequest::NONE);
    CHECK(screen.team_edit().value().problem() == "The team has no name");
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);

    CHECK(screen.apply_action("editor:name-0:Robots", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:grave:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:weapon:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:save", ui) == ScreenRequest::SAVE_TEAM);
    const wh::assets::Team saved = screen.team_edit().value().team();

    // Saved, it is Add a team's and the match's as it is now, and the
    // page goes back to its row.
    save_edited(screen, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(screen.team_edit().has_value());
    CHECK(MenuScreen::focused(ui) == "saved-1");
    REQUIRE(screen.choices().teams.teams().size() == 1);
    CHECK(screen.choices().teams.teams()[0].team == saved);
    // With nothing in the editor there is nothing to save.
    save_edited(screen, ui);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
}

TEST_CASE("X on a worm's field gives it a random name, and Y gives all eight worms one", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui);
    ui.update({.width = WIDE, .height = TALL});
    // Nothing to name with no team in the editor.
    CHECK(screen.apply_action("editor:random-names", ui) == ScreenRequest::NONE);
    CHECK(MenuScreen::focus(ui, "saved-1"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    const auto names = wh::game::random_names();
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            CHECK(screen.apply_action(action, ui) ==
                  (action.starts_with("editor:random") ? ScreenRequest::RANDOM_NAMES : ScreenRequest::NONE));
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };
    const auto names_now = [&screen] {
        std::vector<std::string> now;
        now.reserve(wh::game::TEAM_NAME_COUNT);
        for (std::size_t name = 0; name < wh::game::TEAM_NAME_COUNT; ++name) {
            now.push_back(screen.team_edit().value().name(name));
        }

        return now;
    };

    // The team's own name gets none: X does nothing there.
    CHECK(MenuScreen::focused(ui) == "name-0");
    CHECK(key(Key::F6).empty());
    // With nothing asked, the draws name nobody.
    const std::vector<std::string> before = names_now();
    screen.give_random_names({0, 1, 2, 3, 4, 5, 6, 7}, ui);
    CHECK(names_now() == before);

    // X on the third worm's field names that worm alone, from the first draw.
    CHECK(MenuScreen::focus(ui, "name-3"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::F6) == std::vector<std::string>{"editor:random-name"});
    screen.give_random_names({5, 0, 0, 0, 0, 0, 0, 0}, ui);
    std::vector<std::string> expected = before;
    expected.at(3) = names[5];
    CHECK(names_now() == expected);
    // The field shows it, typed on from there.
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.apply(wh::ui::TextTyped{.text = "X"}));
    CHECK(ui.take_actions() == std::vector<std::string>{std::format("editor:name-3:{}X", names[5])});
    // The draws only once: given again, nobody is named.
    screen.give_random_names({6, 6, 6, 6, 6, 6, 6, 6}, ui);
    CHECK(names_now() == expected);

    // A right click on a field names its worm; a draw goes round the list.
    CHECK(screen.apply_action("editor:random-name-7", ui) == ScreenRequest::RANDOM_NAMES);
    screen.give_random_names({static_cast<std::uint32_t>(names.size() + 1), 0, 0, 0, 0, 0, 0, 0}, ui);
    expected.at(7) = names[1];
    CHECK(names_now() == expected);

    // Y names all eight, each from its own draw, and the team's name stays.
    CHECK(key(Key::F5) == std::vector<std::string>{"editor:random-names"});
    screen.give_random_names({8, 9, 10, 11, 12, 13, 14, 14}, ui);
    for (std::size_t worm = 1; worm < wh::game::TEAM_NAME_COUNT; ++worm) {
        expected.at(worm) = names[std::min(worm + 7, std::size_t{14})];
    }

    CHECK(names_now() == expected);
    CHECK(screen.team_edit().value().problem().empty());

    // While the window asks before a delete, nothing is named.
    CHECK(screen.apply_action("editor:delete", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::F5).empty());
    CHECK(screen.apply_action("editor:random-names", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("editor:random-name-1", ui) == ScreenRequest::NONE);
}

TEST_CASE("Add a team opens no team in the Team editor from a file that couldn't be saved back", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(2), ui, false);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");
    // Its hint is gone, so F5 asks for nothing.
    CHECK(ui.apply(KeyChanged{.key = Key::F5, .down = true}));
    CHECK(ui.take_actions().empty());
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(screen.team_edit().has_value());
    // Its teams still go in the match.
    CHECK(screen.apply_action("saved:1", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().teams.teams().size() == 1);
}

TEST_CASE("the scheme's rules have the lit rule's card on the right, but on a narrow window", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);

    // The card's frame is the only line of its colour right of where the
    // rules' window would end alone in the middle, from the title line down
    // to the footer.
    static constexpr wh::testing::Colour CARD_FRAME{0x3D, 0x2A, 0x6B, 0xFF};
    constexpr std::uint32_t TOP = 100;
    constexpr std::uint32_t BOTTOM = 500;
    constexpr std::size_t FRAME_PIXELS = 500;
    const auto frame_pixels = [&window, &ui](int width, int height) {
        ui.update({.width = width, .height = height});
        ui.update({.width = width, .height = height});
        const auto across = static_cast<std::uint32_t>(width);
        // The window alone is 560dp wide, in the middle, with its lit row;
        // at these sizes a dp is a pixel.
        constexpr std::uint32_t HALF_ALONE = 290;
        const std::uint32_t right_of_alone = (across / 2) + HALF_ALONE;
        const wh::testing::Picture drawn =
            wh::testing::draw_offscreen(window.device, window.window, across, static_cast<std::uint32_t>(height),
                                        {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                        [&ui](const wh::sdl::CommandBuffer& buffer,
                                              const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });
        std::size_t pixels = 0;
        for (std::uint32_t y = TOP; y < BOTTOM; ++y) {
            for (std::uint32_t x = right_of_alone; x < across; ++x) {
                pixels += drawn.at(x, y) == CARD_FRAME ? 1U : 0U;
            }
        }

        return pixels;
    };

    CHECK(frame_pixels(WIDE, TALL) >= FRAME_PIXELS);
    CHECK(frame_pixels(901, 600) >= FRAME_PIXELS);
    CHECK(frame_pixels(900, 600) == 0);
}

namespace {

// Match setup on an interface of its own, in the menu's fonts, and what a
// key asks of it, carried out: the tests of its pages share it.
struct OnMatchSetup {
    OnMatchSetup() {
        CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
    }

    // What a key asks of the page, carried out.
    std::vector<std::string> key(Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    }

    // The same on the Weapons page, as the app does each frame: the screen
    // follows the lit control.
    std::vector<std::string> weapons_key(Key pressed) {
        std::vector<std::string> actions = key(pressed);
        screen.follow_lit_weapon(ui);
        ui.update({.width = WIDE, .height = TALL});
        return actions;
    }

    // Q or E, as the menu hears them.
    void group_key(Key pressed) {
        CHECK(screen.apply_input(KeyChanged{.key = pressed, .down = true}, ui));
        ui.update({.width = WIDE, .height = TALL});
    }

    // No warning was logged, each one shown when one was.
    void check_no_warnings() const {
        for (const wh::testing::Logged& warning : logs.warnings()) {
            UNSCOPED_INFO(warning.text);
        }

        CHECK(logs.warnings().empty());
    }

    HiddenWindow window = hidden_window();
    UI ui = fonted_ui(window);
    CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
};

// The rules of Match setup's scheme, opened by All rules.
struct OnRules : OnMatchSetup {
    OnRules() {
        CHECK(MenuScreen::focus(ui, "all-rules"));
        ui.update({.width = WIDE, .height = TALL});
    }

    // The rule's value shown for the scheme chosen.
    [[nodiscard]] std::int32_t shown(wh::match_setup::SchemeRule rule) const {
        return wh::match_setup::shown_scheme_rule(screen.choices().scheme.bytes(), rule);
    }
};

}  // namespace

// The rules' tests are four, each quick.
TEST_CASE("All rules opens the scheme's rules, whose steppers step the scheme and whose arrows go along them",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnRules rules;
    UI& ui = rules.ui;
    const MenuScreen& screen = rules.screen;
    const auto key = [&rules](Key pressed) { return rules.key(pressed); };
    using wh::match_setup::SchemeRule;
    const auto shown = [&rules](SchemeRule rule) { return rules.shown(rule); };

    // The scheme opened on is built in.
    CHECK(ui.box("menu", "scheme-note").has_value());
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:rules"});
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    // Left and Right step the lit rule, going round, as Enter steps it up.
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"rule:worm-energy:up"});
    CHECK(shown(SchemeRule::WORM_ENERGY) == 150);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"rule:worm-energy:up"});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"rule:worm-energy:down"});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"rule:worm-energy:down"});
    CHECK(shown(SchemeRule::WORM_ENERGY) == 100);
    // Edited, the scheme is user-defined, though the energy is back.
    CHECK(screen.choices().scheme.name() == "[ User defined ]");

    // Down goes along the group's rules; up from its first is the Game tab.
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "rule-wins");
    CHECK(key(Key::UP).empty());
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    rules.check_no_warnings();
}

TEST_CASE("the scheme's rules' tabs Q and E go through their groups and the weapons", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnRules rules;
    UI& ui = rules.ui;
    MenuScreen& screen = rules.screen;
    const auto key = [&rules](Key pressed) { return rules.key(pressed); };
    const auto group_key = [&rules](Key pressed) { rules.group_key(pressed); };
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:rules"});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    // E goes to the next group, on its first rule, and Q back. Q from the
    // first group goes to WORMHEAD, Q from there to the weapons, Q from them
    // to the last group, and E back through the weapons and WORMHEAD to the
    // first, a click each.
    std::ignore = screen.take_sounds();
    group_key(Key::E);
    CHECK(MenuScreen::focused(ui) == "rule-round-time");
    CHECK(screen.take_sounds() == std::vector{wh::ui::Sound::CLICK});
    group_key(Key::Q);
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
    group_key(Key::Q);
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    group_key(Key::Q);
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    group_key(Key::Q);
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-automatic-replays");
    group_key(Key::E);
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    group_key(Key::E);
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    group_key(Key::E);
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
    CHECK(screen.take_sounds() == std::vector(7, wh::ui::Sound::CLICK));

    // The tab has the rules a match plays and no other: Turn mode, its first
    // row, and Turn end and Rising water under it. Stepping Turn mode updates
    // Match setup's scheme and marks it user-defined.
    group_key(Key::Q);
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-end");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "wormhead-rising-water");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "wormhead-rising-water");
    for (const std::string_view hidden :
         {"wormhead-game-mode", "wormhead-ghost-worms", "wormhead-crate-before-attack", "wormhead-attack-from-rope",
          "wormhead-attack-target", "wormhead-fog-of-war", "wormhead-water-first-turn"}) {
        CAPTURE(hidden);
        CHECK_FALSE(ui.box("menu", hidden).has_value());
    }

    // Rising water's settings come with its switch, and go with it.
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"wormhead:rising-water:up"});
    CHECK(screen.choices().scheme.wormhead_rules().rising_water == wh::assets::WormheadRisingWaterRule{});
    CHECK(MenuScreen::focused(ui) == "wormhead-rising-water");
    for (const std::string_view setting :
         {"wormhead-water-first-turn", "wormhead-water-interval", "wormhead-water-rise"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == setting);
    }
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"wormhead:water-rise:up"});
    CHECK(screen.choices().scheme.wormhead_rules().rising_water ==
          wh::assets::WormheadRisingWaterRule{.first_turn = 16, .interval = 1, .rise_pixels = 30});
    CHECK(MenuScreen::focus(ui, "wormhead-rising-water"));
    CHECK(key(Key::LEFT) == std::vector<std::string>{"wormhead:rising-water:down"});
    CHECK(MenuScreen::focused(ui) == "wormhead-rising-water");
    CHECK_FALSE(screen.choices().scheme.has_wormhead_rules());
    CHECK_FALSE(ui.box("menu", "wormhead-water-rise").has_value());
    CHECK(key(Key::UP).empty());
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    const std::string turn_mode_before = shown_words(ui, "menu", "wormhead-turn-mode").value_or("");
    CHECK_THAT(turn_mode_before, Catch::Matchers::ContainsSubstring("Sequential"));
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"wormhead:turn-mode:up"});
    CHECK(screen.choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);
    CHECK(screen.choices().scheme.name() == "[ User defined ]");
    const std::string turn_mode_after = shown_words(ui, "menu", "wormhead-turn-mode").value_or("");
    CHECK_THAT(turn_mode_after, Catch::Matchers::ContainsSubstring("Simultaneous"));
    CHECK(key(Key::LEFT) == std::vector<std::string>{"wormhead:turn-mode:down"});
    CHECK(screen.choices().scheme.wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SEQUENTIAL);

    // A scheme that holds a rule no match plays yet shows the rule's row, so
    // that it can be put back. With every such rule set, as a scheme from a
    // file may have them, all 15 rows show, the settings of Fog of war and
    // Rising water among them, and the keyboard walks every row across all
    // three islands inside the scrollable rules container at 640x480.
    for (const std::string_view set :
         {"wormhead:game-mode:up", "wormhead:ghost-worms:up", "wormhead:crate-before-attack:up",
          "wormhead:attack-from-rope:up", "wormhead:attack-target:up", "wormhead:fog-of-war:up",
          "wormhead:rising-water:up"}) {
        CHECK(screen.apply_action(set, ui) == ScreenRequest::NONE);
    }
    ui.update({.width = 640, .height = 480});
    CHECK(MenuScreen::focus(ui, "wormhead-turn-mode"));
    ui.update({.width = 640, .height = 480});
    constexpr std::array<std::string_view, 14> NEXT_ROWS{{
        "wormhead-turn-end",
        "wormhead-game-mode",
        "wormhead-ghost-worms",
        "wormhead-crate-before-attack",
        "wormhead-attack-from-rope",
        "wormhead-attack-target",
        "wormhead-fog-of-war",
        "wormhead-fog-radius",
        "wormhead-fog-cell-size",
        "wormhead-fog-line-of-sight",
        "wormhead-rising-water",
        "wormhead-water-first-turn",
        "wormhead-water-interval",
        "wormhead-water-rise",
    }};
    for (const std::string_view expected : NEXT_ROWS) {
        CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
        ui.update({.width = 640, .height = 480});
        CHECK(MenuScreen::focused(ui) == expected);
    }
    const std::optional<wh::rmlui::PageBox> scroll = ui.box("menu", "rules-scroll");
    const std::optional<wh::rmlui::PageBox> last = ui.box("menu", "wormhead-water-rise");
    REQUIRE(scroll.has_value());
    REQUIRE(last.has_value());
    const wh::rmlui::PageBox& scroll_box = scroll.value();
    const wh::rmlui::PageBox& last_row = last.value();
    CAPTURE(scroll_box.top, scroll_box.height, last_row.top, last_row.height);
    CHECK(last_row.top >= scroll_box.top);
    CHECK(last_row.top + last_row.height <= scroll_box.top + scroll_box.height);

    // Put back while it is lit, such a rule's row goes and the light moves to
    // the tab's first row. A setting's row goes with its switch.
    CHECK(MenuScreen::focus(ui, "wormhead-ghost-worms"));
    ui.update({.width = 640, .height = 480});
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"wormhead:ghost-worms:up"});
    CHECK_FALSE(screen.choices().scheme.wormhead_rules().ghost_worms);
    CHECK_FALSE(ui.box("menu", "wormhead-ghost-worms").has_value());
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    CHECK(MenuScreen::focus(ui, "wormhead-fog-of-war"));
    ui.update({.width = 640, .height = 480});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"wormhead:fog-of-war:down"});
    CHECK_FALSE(ui.box("menu", "wormhead-fog-of-war").has_value());
    CHECK_FALSE(ui.box("menu", "wormhead-fog-radius").has_value());
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    CHECK(ui.box("menu", "wormhead-water-rise").has_value());

    // Across 640x480, 800x600, 1024x768, and 1280x720 the section tray with
    // all eight tabs stays single-line, inside the window margin, and strictly
    // to the right of the "Scheme" title on both SCHEME_RULES and
    // SCHEME_WEAPONS.
    constexpr std::array<std::pair<int, int>, 4> RESOLUTIONS{{
        {640, 480},
        {800, 600},
        {1024, 768},
        {1280, 720},
    }};
    for (const auto& [width, height] : RESOLUTIONS) {
        ui.update({.width = width, .height = height});
        const std::optional<wh::rmlui::PageBox> title_box = ui.box("menu", "scheme-title");
        const std::optional<wh::rmlui::PageBox> tray_box = ui.box("menu", "section-line");
        REQUIRE(title_box.has_value());
        REQUIRE(tray_box.has_value());
        const wh::rmlui::PageBox& title = title_box.value();
        const wh::rmlui::PageBox& tray = tray_box.value();
        CAPTURE(width, height, title.left, title.width, tray.left, tray.width, tray.height);
        CHECK(title.left + title.width + 10 <= tray.left);
        CHECK(tray.left + tray.width <= width - 28);
        CHECK(tray.height <= 42);
    }

    group_key(Key::Q);
    REQUIRE(screen.page() == MenuPage::SCHEME_WEAPONS);
    for (const auto& [width, height] : RESOLUTIONS) {
        ui.update({.width = width, .height = height});
        const std::optional<wh::rmlui::PageBox> title_box = ui.box("menu", "scheme-title");
        const std::optional<wh::rmlui::PageBox> tray_box = ui.box("menu", "section-line");
        REQUIRE(title_box.has_value());
        REQUIRE(tray_box.has_value());
        const wh::rmlui::PageBox& title = title_box.value();
        const wh::rmlui::PageBox& tray = tray_box.value();
        CAPTURE(width, height, title.left, title.width, tray.left, tray.width, tray.height);
        CHECK(title.left + title.width + 10 <= tray.left);
        CHECK(tray.left + tray.width <= width - 28);
        CHECK(tray.height <= 42);
    }

    rules.check_no_warnings();
}

TEST_CASE("the title line's tabs go from the scheme's rules to its weapons, and from them to a group of rules",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnRules rules;
    UI& ui = rules.ui;
    MenuScreen& screen = rules.screen;
    CHECK(rules.key(Key::RETURN) == std::vector<std::string>{"match:rules"});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    // The weapons' tab on the title line, and from there a group's.
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("rules:group:time", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-round-time");

    rules.check_no_warnings();
}

TEST_CASE("a group of the scheme's rules chosen by its section steps as the others do, and Back is on All rules",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnRules rules;
    UI& ui = rules.ui;
    MenuScreen& screen = rules.screen;
    const auto key = [&rules](Key pressed) { return rules.key(pressed); };
    using wh::match_setup::SchemeRule;
    const auto shown = [&rules](SchemeRule rule) { return rules.shown(rule); };
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:rules"});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    // A group chosen by its section; with no objects, their count, dud
    // mines and the fuse go.
    CHECK(screen.apply_action("rules:group:objects", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "rule-objects");
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "rule-object-count");
    CHECK(key(Key::UP).empty());
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"rule:objects:up"});
    CHECK(shown(SchemeRule::OBJECTS) == 0);
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "rule-objects");

    // Back is on All rules, and the edited scheme isn't built in any more.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "all-rules");
    CHECK_FALSE(ui.box("menu", "scheme-note").has_value());

    // Opened again, the rules start on their first group.
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");

    rules.check_no_warnings();
}

namespace {

// The Bazooka's tile, the first, on the Weapons page.
constexpr float ON_BAZOOKA_X = 100.0F;
constexpr float ON_FIRST_TILES_Y = 215.0F;

// Match setup's Weapons page, and the weapon's value its scheme has.
struct OnWeapons : OnMatchSetup {
    [[nodiscard]] std::int32_t value(wh::assets::SchemeWeapon weapon, wh::match_setup::WeaponValue shown) const {
        return wh::match_setup::weapon_value(screen.choices().scheme.bytes(), weapon, shown);
    }
};

}  // namespace

// The Weapons page's tests are two, each quick.
TEST_CASE("Weapons opens the scheme's weapons, whose tiles step their values and whose arrows go through them",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnWeapons weapons;
    UI& ui = weapons.ui;
    MenuScreen& screen = weapons.screen;
    const auto key = [&weapons](Key pressed) { return weapons.weapons_key(pressed); };
    using wh::assets::SchemeWeapon;
    using wh::match_setup::WeaponValue;
    const auto value = [&weapons](SchemeWeapon weapon, WeaponValue shown) { return weapons.value(weapon, shown); };

    // Down from the last quick option is Weapons, and left of it nothing.
    CHECK(MenuScreen::focus(ui, "placing-worms"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::DOWN).empty());
    CHECK(MenuScreen::focused(ui) == "weapons");
    for (const auto& [width, height] : {std::pair{WIDE, TALL}, std::pair{640, 480}}) {
        ui.update({.width = width, .height = height});
        CHECK(ui.apply(KeyChanged{.key = Key::LEFT, .down = true}));
        ui.update({.width = width, .height = height});
        CHECK(MenuScreen::focused(ui) == "weapons");
    }

    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:weapons"});
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    CHECK(key(Key::RIGHT).empty());
    CHECK(key(Key::LEFT).empty());

    // Y (F5) adds one to the lit tile's ammo, as Enter does, and X (F6)
    // takes one away.
    const std::int32_t ammo = value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO);
    constexpr std::int32_t AMMO_STEPS = wh::match_setup::INFINITE_AMMO + 1;
    CHECK(key(Key::F5) == std::vector<std::string>{"weapons:more"});
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == (ammo + 1) % AMMO_STEPS);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:more:weapon-0"});
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == (ammo + 2) % AMMO_STEPS);
    CHECK(key(Key::F6) == std::vector<std::string>{"weapons:less"});
    CHECK(key(Key::F6) == std::vector<std::string>{"weapons:less"});
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == ammo);

    // A right click takes one from the tile under the pointer, though the
    // keys lit another since the pointer came onto it.
    CHECK(ui.apply(PointerMoved{.x = ON_BAZOOKA_X, .y = ON_FIRST_TILES_Y}));
    CHECK(key(Key::RIGHT).empty());
    CHECK(key(Key::RIGHT).empty());
    CHECK(MenuScreen::focused(ui) == "weapon-2");
    const std::int32_t mortar = value(SchemeWeapon::MORTAR, WeaponValue::AMMO);
    CHECK(ui.apply(
        PointerButtonChanged{.button = PointerButton::RIGHT, .down = true, .x = ON_BAZOOKA_X, .y = ON_FIRST_TILES_Y}));
    CHECK(ui.apply(
        PointerButtonChanged{.button = PointerButton::RIGHT, .down = false, .x = ON_BAZOOKA_X, .y = ON_FIRST_TILES_Y}));
    const std::vector<std::string> right = ui.take_actions();
    CHECK(right == std::vector<std::string>{"weapons:less:weapon-0"});
    for (const std::string& action : right) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) ==
          (ammo + wh::match_setup::INFINITE_AMMO) % (wh::match_setup::INFINITE_AMMO + 1));
    CHECK(value(SchemeWeapon::MORTAR, WeaponValue::AMMO) == mortar);
    CHECK(screen.apply_action("weapons:more:weapon-0", ui) == ScreenRequest::NONE);
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) == ammo);
    // The pointer goes; the keys go on from the Bazooka.
    CHECK(ui.apply(PointerMoved{.x = 0.0F, .y = 0.0F}));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focus(ui, "weapon-0"));
    ui.update({.width = WIDE, .height = TALL});

    // The arrows go through the tiles; up from the first row are the
    // switches, up from them Show, and up from it the Game tab.
    CHECK(key(Key::RIGHT).empty());
    CHECK(MenuScreen::focused(ui) == "weapon-1");
    CHECK(key(Key::LEFT).empty());
    for (const char* up : {"team-weapons", "weapon-show", "tab-game"}) {
        CHECK(key(Key::UP).empty());
        CHECK(MenuScreen::focused(ui) == up);
    }

    for (const char* down : {"weapon-show", "team-weapons"}) {
        CHECK(key(Key::DOWN).empty());
        CHECK(MenuScreen::focused(ui) == down);
    }

    // The switch turns the team weapons, and with them their tiles.
    const bool team = wh::match_setup::team_weapons_allowed(screen.choices().scheme.bytes());
    CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:team"});
    CHECK(wh::match_setup::team_weapons_allowed(screen.choices().scheme.bytes()) != team);
    CHECK(key(Key::F5).empty());
    CHECK(key(Key::F6).empty());

    // On a team weapon's tile, off with them, a press only says no, and Y
    // and X are nothing.
    const bool off = !wh::match_setup::team_weapons_allowed(screen.choices().scheme.bytes());
    if (!off) {
        CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:team"});
    }

    CHECK(MenuScreen::focus(ui, "weapon-31"));
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lit_weapon(ui);
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = ui.take_sounds();
    std::ignore = screen.take_sounds();
    const auto before_off = screen.choices().scheme;
    CHECK(key(Key::F5).empty());
    CHECK(key(Key::F6).empty());
    CHECK(screen.choices().scheme == before_off);
    CHECK(ui.take_sounds().empty());
    CHECK(screen.take_sounds().empty());
    CHECK(key(Key::RETURN).empty());
    CHECK(ui.take_sounds() == std::vector{wh::ui::Sound::REFUSED});

    // On a tab, Y and X step no tile.
    CHECK(MenuScreen::focus(ui, "tab-game"));
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lit_weapon(ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::F5).empty());
    CHECK(key(Key::F6).empty());

    weapons.check_no_warnings();
}

TEST_CASE("the Weapons page's tiles step the value Show chooses, which the right stick and a middle click choose too",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    OnWeapons weapons;
    UI& ui = weapons.ui;
    MenuScreen& screen = weapons.screen;
    const auto key = [&weapons](Key pressed) { return weapons.weapons_key(pressed); };
    using wh::assets::SchemeWeapon;
    using wh::match_setup::WeaponValue;
    const auto value = [&weapons](SchemeWeapon weapon, WeaponValue shown) { return weapons.value(weapon, shown); };
    CHECK(MenuScreen::focus(ui, "weapons"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:weapons"});
    CHECK(MenuScreen::focused(ui) == "weapon-0");

    // Right on Show chooses the next value, as Enter on it does, and Left
    // the one before, going round, a click each.
    CHECK(MenuScreen::focus(ui, "weapon-show"));
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = ui.take_sounds();
    CHECK(key(Key::RIGHT) == std::vector<std::string>{"weapons:next-value"});
    CHECK(ui.take_sounds() == std::vector{wh::ui::Sound::CLICK});
    CHECK(MenuScreen::focused(ui) == "weapon-show");
    CHECK(MenuScreen::focus(ui, "weapon-3"));
    ui.update({.width = WIDE, .height = TALL});
    const std::int32_t power = value(SchemeWeapon::GRENADE, WeaponValue::POWER);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:more:weapon-3"});
    CHECK(value(SchemeWeapon::GRENADE, WeaponValue::POWER) == (power + 1) % 5);
    CHECK(MenuScreen::focus(ui, "weapon-show"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"weapons:previous-value"});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"weapons:previous-value"});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:next-value"});
    CHECK(key(Key::LEFT) == std::vector<std::string>{"weapons:previous-value"});
    CHECK(MenuScreen::focus(ui, "weapon-3"));
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lit_weapon(ui);
    ui.update({.width = WIDE, .height = TALL});
    const std::int32_t crates = value(SchemeWeapon::GRENADE, WeaponValue::CRATES);
    CHECK(key(Key::F6) == std::vector<std::string>{"weapons:less"});
    CHECK(value(SchemeWeapon::GRENADE, WeaponValue::CRATES) == (crates + 5) % 6);
    CHECK(screen.apply_action("weapons:show:delay", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("weapons:more:weapon-3", ui) == ScreenRequest::NONE);
    CHECK(value(SchemeWeapon::GRENADE, WeaponValue::CRATES) == (crates + 5) % 6);

    // The right stick chooses the value as Show does, once each time it's
    // pushed over.
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_VALUE, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_VALUE, .down = false}, ui));
    CHECK(screen.take_sounds() == std::vector{wh::ui::Sound::CLICK});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "weapon-3");
    const std::int32_t chance = value(SchemeWeapon::GRENADE, WeaponValue::CRATES);
    CHECK(key(Key::F5) == std::vector<std::string>{"weapons:more"});
    CHECK(value(SchemeWeapon::GRENADE, WeaponValue::CRATES) == (chance + 1) % 6);
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_VALUE, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_VALUE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    const std::int32_t power_now = value(SchemeWeapon::GRENADE, WeaponValue::POWER);
    CHECK(key(Key::F6) == std::vector<std::string>{"weapons:less"});
    CHECK(value(SchemeWeapon::GRENADE, WeaponValue::POWER) == (power_now + 4) % 5);

    // A middle click on a tile chooses the next value, Delay, and lights the
    // tile.
    CHECK(ui.apply(PointerMoved{.x = ON_BAZOOKA_X, .y = ON_FIRST_TILES_Y}));
    for (const bool down : {true, false}) {
        CHECK(ui.apply(PointerButtonChanged{
            .button = PointerButton::MIDDLE, .down = down, .x = ON_BAZOOKA_X, .y = ON_FIRST_TILES_Y}));
    }

    const std::vector<std::string> middle = ui.take_actions();
    CHECK(middle == std::vector<std::string>{"weapons:next-value"});
    for (const std::string& action : middle) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }

    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lit_weapon(ui);
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    const std::int32_t delay = value(SchemeWeapon::BAZOOKA, WeaponValue::DELAY);
    CHECK(key(Key::F5) == std::vector<std::string>{"weapons:more"});
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::DELAY) != delay);
    CHECK(ui.apply(PointerMoved{.x = 0.0F, .y = 0.0F}));
    ui.update({.width = WIDE, .height = TALL});

    // Back is on Weapons; opened again, the page shows the ammo.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "weapons");
    // Elsewhere the weapons' actions are nothing, and the right stick too.
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::NEXT_VALUE, .down = true}, ui));
    CHECK_FALSE(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_VALUE, .down = true}, ui));
    const auto before = screen.choices().scheme;
    CHECK(screen.apply_action("weapons:more:weapon-0", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().scheme == before);
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    const std::int32_t again = value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"weapons:more:weapon-0"});
    CHECK(value(SchemeWeapon::BAZOOKA, WeaponValue::AMMO) != again);

    weapons.check_no_warnings();
}

TEST_CASE("without the pad the Weapons page's footer shows the keys' hints, and none of the pad's", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lit_weapon(ui);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "weapon-0");

    // Each hint's glyph is a cream cap, its top a run of cream wider than
    // any letter's stroke; the most runs on one line of the footer are its
    // caps.
    const wh::testing::Picture drawn = wh::testing::draw_offscreen(
        window.device, window.window, WIDE, TALL, {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
        [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
            ui.draw(buffer, frame);
        });
    static constexpr wh::testing::Colour CREAM{0xFF, 0xF4, 0xDF, 0xFF};
    constexpr std::uint32_t FOOT_TOP = 666;
    constexpr std::uint32_t CAP_RUN = 14;
    std::size_t caps = 0;
    for (std::uint32_t y = FOOT_TOP; y < drawn.height; ++y) {
        std::size_t runs = 0;
        std::uint32_t run = 0;
        for (std::uint32_t x = 0; x < drawn.width; ++x) {
            run = drawn.at(x, y) == CREAM ? run + 1 : 0;
            runs += run == CAP_RUN ? 1U : 0U;
        }

        caps = std::max(caps, runs);
    }

    // F5 More, F6 Less and Esc Back to Match setup, with no RS Value.
    CHECK(caps == 3);
}

TEST_CASE("a row of weapon tiles has as many as the window's width has room for, up to ten", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);

    // Down from the first tile goes to the first of the next row. A tile
    // stays wide enough for the longest name; the card beside the tiles,
    // from 1101dp, takes their room. At 1x each width is as many dp, where
    // Automatic would lay every 16:9 window out at 1280 dp.
    ui.set_scale(1.0F);

    struct Row {
        int width = 0;
        int height = 0;
        int tiles = 0;
    };

    for (const Row row :
         {Row{.width = 640, .height = 480, .tiles = 4}, Row{.width = 800, .height = 480, .tiles = 5},
          Row{.width = 1000, .height = 562, .tiles = 6}, Row{.width = 1080, .height = 607, .tiles = 7},
          Row{.width = 1150, .height = 647, .tiles = 5}, Row{.width = WIDE, .height = TALL, .tiles = 6},
          Row{.width = 1400, .height = 787, .tiles = 7}, Row{.width = 1500, .height = 843, .tiles = 8},
          Row{.width = 1680, .height = 945, .tiles = 9}, Row{.width = 1920, .height = 1080, .tiles = 10},
          Row{.width = 2560, .height = 1440, .tiles = 10}}) {
        INFO(row.width << "x" << row.height);
        ui.update({.width = row.width, .height = row.height});
        CHECK(MenuScreen::focus(ui, "weapon-0"));
        ui.update({.width = row.width, .height = row.height});
        CHECK(ui.apply(KeyChanged{.key = Key::DOWN, .down = true}));
        ui.update({.width = row.width, .height = row.height});
        CHECK(MenuScreen::focused(ui) == std::format("weapon-{}", row.tiles));
    }
}

TEST_CASE("the Weapons page's tiles show WA.exe's icons only once every one of them reads", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    const CapturedLogs logs;
    wh::app::show_weapon_icons(ui, wh::assets::test::weapon_icons_program());
    ui.update({.width = WIDE, .height = TALL});
    CHECK(logs.warnings().empty());

    // One missing, or no program: no tile shows one, and the log says how
    // many read.
    const auto bazooka = wh::ids::weapon_icon_resource(wh::ids::Weapon::BAZOOKA);
    REQUIRE(bazooka.has_value());
    wh::app::show_weapon_icons(ui, wh::assets::test::weapon_icons_program(bazooka));
    ui.update({.width = WIDE, .height = TALL});
    wh::app::show_weapon_icons(ui, {});
    ui.update({.width = WIDE, .height = TALL});
    const std::vector<wh::testing::Logged> expected{
        {.level = spdlog::level::warn, .text = "the scheme's weapons show no icons: 57 of 58 read from WA.exe"},
        {.level = spdlog::level::warn, .text = "the scheme's weapons show no icons: 0 of 58 read from WA.exe"},
    };
    CHECK(logs.warnings() == expected);
}

TEST_CASE("a tab left keeps its page and its lit control, which choosing it again shows", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    const auto choose = [&screen, &ui, &update](std::string_view action) {
        CHECK(screen.apply_action(action, ui) != ScreenRequest::QUIT);
        update();
    };

    // Match setup with a quick option lit, and the Settings tab's sound
    // with its music volume lit.
    choose("game:play");
    CHECK(MenuScreen::focus(ui, "worm-select"));
    choose("tab:settings");
    choose("section:sound");
    CHECK(MenuScreen::focus(ui, "ui-music"));
    choose("tab:replays");
    CHECK(screen.page() == MenuPage::REPLAYS);
    choose("tab:game");
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "worm-select");
    choose("tab:settings");
    CHECK(screen.page() == MenuPage::SETTINGS_SOUND);
    CHECK(MenuScreen::focused(ui) == "ui-music");

    // The Team editor keeps its team on another tab, and drops it as it is
    // left for Add a team.
    choose("tab:game");
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    update();
    CHECK(MenuScreen::focus(ui, "saved-1"));
    choose("editor:open");
    REQUIRE(screen.page() == MenuPage::TEAM_EDITOR);
    choose("tab:replays");
    REQUIRE(screen.team_edit().has_value());
    choose("tab:game");
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value().place() == 1);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK_FALSE(screen.team_edit().has_value());
    CHECK(MenuScreen::focused(ui) == "saved-1");

    // So does the Map editor its map, rolled since it opened.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    choose("match:map-editor");
    REQUIRE(screen.page() == MenuPage::MAP_EDITOR);
    screen.roll_map(1, 2, ui);
    REQUIRE(screen.map_edit().has_value());
    const wh::game::MapEdit rolled = screen.map_edit().value();
    choose("tab:settings");
    choose("tab:game");
    CHECK(screen.page() == MenuPage::MAP_EDITOR);
    REQUIRE(screen.map_edit().has_value());
    CHECK(screen.map_edit().value() == rolled);

    // Left on another folder's saved teams, the Game tab opens afresh.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    update();
    CHECK(MenuScreen::focus(ui, "saved-2"));
    choose("tab:settings");
    screen.drop_teams();
    choose("tab:game");
    CHECK(screen.page() == MenuPage::GAME);
    CHECK(MenuScreen::focused(ui) != "saved-2");
}

TEST_CASE("the Map editor's Import lists the pictures, asks how to fit one of another size, and imports it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    screen.new_map(1U, ui);
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    update();
    REQUIRE(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    update();
    REQUIRE(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
    update();
    REQUIRE(screen.page() == MenuPage::MAP_EDITOR);
    const wh::assets::MapHeader opened = screen.map_edit().value().map();

    const auto red = wh::assets::Rgb{.red = 200, .green = 10, .blue = 10};
    const auto open_picture = [&](std::uint32_t width, std::uint32_t height) {
        REQUIRE(screen.apply_action("mapfiles:import", ui) == ScreenRequest::LIST_IMPORT_PICTURES);
        update();
        screen.show_import_pictures({"Moon.bmp", "Sun.tga"}, ui);
        update();
        CHECK(MenuScreen::focused(ui) == "saved-map-0");
        REQUIRE(screen.apply_action("mapfiles:row:1", ui) == ScreenRequest::NONE);
        CHECK(screen.map_files().work() == wh::app::MapFilesWindow::Work::READ);
        CHECK(screen.map_files().file() == "Sun.tga");
        update();
        CHECK(ui.box("menu", "files-work").has_value());
        // Not cut yet, the picture leaves the editor as it was.
        screen.cut_import_picture(ui);
        CHECK(screen.map_files().work() == wh::app::MapFilesWindow::Work::READ);
        wh::assets::RgbPicture picture{.width = width, .height = height, .pixels = {}};
        picture.pixels.assign(std::size_t{width} * height, red);
        screen.import_picture_read(std::move(picture), ui);
        update();
    };

    // Unread, the list shows again with nothing imported.
    const wh::game::MapEdit before = screen.map_edit().value();
    REQUIRE(screen.apply_action("mapfiles:import", ui) == ScreenRequest::LIST_IMPORT_PICTURES);
    screen.show_import_pictures({"Moon.bmp"}, ui);
    REQUIRE(screen.apply_action("mapfiles:row:0", ui) == ScreenRequest::NONE);
    screen.import_picture_unread(ui);
    update();
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::IMPORT);
    CHECK(screen.map_files().work() == wh::app::MapFilesWindow::Work::NONE);
    CHECK(screen.map_edit().value() == before);
    REQUIRE(screen.apply_action("mapfiles:cancel", ui) == ScreenRequest::NONE);
    update();

    // A picture of a map's size is cut with no question, its header kept,
    // and the window closes on Import a picture.
    open_picture(1920, 696);
    CHECK(screen.map_files().work() == wh::app::MapFilesWindow::Work::CUT);
    screen.cut_import_picture(ui);
    update();
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(MenuScreen::focused(ui) == "import-map");
    REQUIRE(screen.map_edit().value().colour());
    CHECK(screen.map_edit().value().map() == opened);
    CHECK(screen.map_edit().value().picture().value().width == 1920);
    CHECK(screen.map_edit().value().picture().value().palette_count == 65);
    CHECK(screen.map_edit().value().picture().value().pixels.front() == 1);

    // A smaller one asks first, on STRETCH; back centres it on 0.
    open_picture(2, 2);
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::FIT);
    CHECK(MenuScreen::focused(ui) == "map-fit-stretch");
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK(screen.map_files().work() == wh::app::MapFilesWindow::Work::CUT);
    CHECK(ui.box("menu", "map-fit-work").has_value());
    screen.cut_import_picture(ui);
    update();
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK_FALSE(ui.box("menu", "map-fit-work").has_value());
    CHECK(MenuScreen::focused(ui) == "import-map");
    const auto& centred = screen.map_edit().value().picture().value().pixels;
    CHECK(centred.front() == 0);
    CHECK(centred[(std::size_t{347} * 1920) + 959] == 1);

    // STRETCH fills the map with it.
    open_picture(2, 2);
    CHECK(screen.apply_action("mapfiles:stretch", ui) == ScreenRequest::NONE);
    screen.cut_import_picture(ui);
    update();
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(screen.map_edit().value().picture().value().pixels.front() == 1);

    // A picture read with no list open is dropped.
    const wh::game::MapEdit kept = screen.map_edit().value();
    screen.import_picture_read(wh::assets::RgbPicture{.width = 1920, .height = 696, .pixels = {}}, ui);
    screen.cut_import_picture(ui);
    CHECK(screen.map_edit().value() == kept);
    CHECK(logs.warnings().empty());
}

TEST_CASE("the Map editor's saved maps window keeps the keys, lights its rows, and closes as the editor does",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    screen.new_map(1U, ui);
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    update();

    // Off the editor, its window's actions ask nothing.
    CHECK(screen.apply_action("mapfiles:load", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.map_files().kind().has_value());
    REQUIRE(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    update();
    REQUIRE(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
    update();
    REQUIRE(screen.page() == MenuPage::MAP_EDITOR);
    const wh::game::MapEdit opened = screen.map_edit().value();

    // Load a saved map asks for the rows; the first is lit once listed.
    CHECK(screen.apply_action("mapfiles:load", ui) == ScreenRequest::LIST_SAVED_MAPS);
    update();
    CHECK(MenuScreen::focused(ui) == "files-cancel");
    screen.show_saved_maps({{.kind = wh::game::SavedMapKind::FOLDER, .name = "Caves"},
                            {.kind = wh::game::SavedMapKind::MAP, .name = "Rocks.LEV"}},
                           ui);
    update();
    CHECK(MenuScreen::focused(ui) == "saved-map-0");

    // While it shows, the editor's own controls ask nothing, and keys but
    // back go to its rows.
    CHECK(screen.apply_action("mapedit:roll", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("mapedit:theme:up", ui) == ScreenRequest::NONE);
    CHECK(screen.map_edit().value() == opened);
    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::DOWN, .down = true}, ui));
    CHECK(MenuScreen::focus(ui, "saved-map-1"));

    // X on a folder asks nothing; on the map, the question opens on CANCEL,
    // which goes back to the list on the map's row.
    REQUIRE(MenuScreen::focus(ui, "saved-map-0"));
    CHECK(screen.apply_action("mapfiles:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    REQUIRE(MenuScreen::focus(ui, "saved-map-1"));
    CHECK(screen.apply_action("mapfiles:delete", ui) == ScreenRequest::NONE);
    update();
    CHECK(MenuScreen::focused(ui) == "map-delete-cancel");
    CHECK(screen.apply_action("mapfiles:delete-file", ui) == ScreenRequest::DELETE_SAVED_MAP);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(MenuScreen::focused(ui) == "saved-map-1");

    // With nothing lit, X asks nothing; a load not asked for is passed over.
    REQUIRE(MenuScreen::focus(ui, "files-cancel"));
    CHECK(screen.apply_action("mapfiles:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::LIST);
    CHECK(screen.apply_action("mapfiles:row:0", ui) == ScreenRequest::LIST_SAVED_MAPS);
    CHECK(screen.map_files().folder().size() == 1);

    // A held back key closes it once; back on Load a saved map.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true, .repeat = true}, ui));
    CHECK(screen.map_files().kind().has_value());
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(MenuScreen::focused(ui) == "load-map");
    screen.saved_map_loaded(wh::game::MapEdit(wh::game::seeded_map(9U)), ui);
    CHECK(screen.map_edit().value() == opened);

    // Save this map opens on its box; a refused name sounds so, and back
    // closes the window on Save this map.
    CHECK(screen.apply_action("mapfiles:save-as", ui) == ScreenRequest::NONE);
    update();
    CHECK(MenuScreen::focused(ui) == "map-name");
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_action("mapfiles:save:  ", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(screen.apply_action("mapfiles:save:Rocks", ui) == ScreenRequest::SAVE_MAP);
    screen.ask_save_map_over(ui);
    CHECK(screen.map_files().asks_over());
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    CHECK(MenuScreen::focused(ui) == "save-map");
    screen.map_saved(ui);
    CHECK_FALSE(screen.map_files().kind().has_value());

    // Off the editor, the window starts afresh at the top of SavedLevels.
    CHECK(screen.apply_action("mapfiles:load", ui) == ScreenRequest::LIST_SAVED_MAPS);
    CHECK(screen.map_files().folder().size() == 1);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    update();
    REQUIRE(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.map_files() == wh::app::MapFilesWindow());
    CHECK(logs.warnings().empty());
}

TEST_CASE(
    "the Map editor on a colour map refuses its shapes and sliders, cuts over 113 colours on USE and Save, and "
    "refuses USE THIS MAP at a size no match plays",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    screen.new_map(1U, ui);
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    update();
    REQUIRE(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    update();
    const auto load_edit = [&](wh::game::MapEdit edit) {
        if (screen.page() != MenuPage::MAP_EDITOR) {
            REQUIRE(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
            update();
        }
        REQUIRE(screen.page() == MenuPage::MAP_EDITOR);
        REQUIRE(screen.apply_action("mapfiles:load", ui) == ScreenRequest::LIST_SAVED_MAPS);
        screen.show_saved_maps({{.kind = wh::game::SavedMapKind::MAP, .name = "Rocks.PNG"}}, ui);
        update();
        REQUIRE(screen.apply_action("mapfiles:row:0", ui) == ScreenRequest::LOAD_SAVED_MAP);
        screen.saved_map_loaded(std::move(edit), ui);
        update();
        REQUIRE(screen.map_edit().value().colour());
    };
    const auto load_picture = [&](std::uint16_t colours) {
        wh::game::MapEdit edit(wh::game::seeded_map(5U));
        edit.load_png(colour_picture(edit.map(), colours));
        load_edit(std::move(edit));
    };

    // The shapes, the roll and the sliders are off: each sounds so and
    // leaves the map as it was.
    load_picture(2);
    const wh::game::MapEdit loaded = screen.map_edit().value();
    std::ignore = screen.take_sounds();
    for (const std::string_view action :
         {"mapedit:shape:up", "mapedit:roll", "mapedit:bridges:up", "mapedit:objects:down"}) {
        CAPTURE(action);
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    }

    CHECK(screen.map_edit().value() == loaded);

    // The theme still changes; USE THIS MAP makes the picture the match's.
    CHECK(screen.apply_action("mapedit:theme:up", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds().empty());
    const wh::game::MatchMapSource used = screen.map_edit().value().source();
    CHECK(std::holds_alternative<wh::game::MapFile>(used));
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    update();
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().map == used);

    // Over 113 colours, USE THIS MAP cuts them to 113 first, as WA.exe's OK
    // does, and the match plays the cut map.
    const auto many_colours = [&] {
        wh::game::MapEdit edit(wh::game::seeded_map(5U));
        edit.load_png(colour_picture(edit.map(), static_cast<std::uint16_t>(wh::assets::MOST_MAP_COLOURS + 1)));
        return edit;
    };
    wh::game::MapEdit cut = many_colours();
    cut.cut_colours();
    load_edit(many_colours());
    REQUIRE(screen.map_edit().value().too_many_colours());
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds().empty());
    update();
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().map == cut.source());

    // Save this map opens its window, and SAVE cuts them before the map is
    // saved, as WA.exe's Save does.
    load_edit(many_colours());
    CHECK(ui.box("menu", "map-colours").has_value());
    CHECK(screen.apply_action("mapfiles:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.map_files().kind() == wh::app::MapFilesWindow::Kind::SAVE);
    CHECK(screen.map_edit().value().too_many_colours());
    CHECK(screen.apply_action("mapfiles:save:Many", ui) == ScreenRequest::SAVE_MAP);
    CHECK(screen.map_edit().value() == cut);
    // The editor shows the cut map: its note of too many colours goes.
    update();
    CHECK_FALSE(ui.box("menu", "map-colours").has_value());
    CHECK(screen.apply_action("mapfiles:cancel", ui) == ScreenRequest::NONE);
    update();

    // Both are refused for an .IMG of 16 x 8, which no match plays.
    wh::game::MapEdit small(wh::game::seeded_map(5U));
    wh::assets::PalettedPicture picture{.width = 16, .height = 8, .palette = {}, .palette_count = 2, .pixels = {}};
    picture.pixels.assign(std::size_t{16} * 8, 1);
    small.load_picture(picture);
    load_edit(std::move(small));
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(screen.page() == MenuPage::MAP_EDITOR);
    CHECK(screen.choices().map == cut.source());
    CHECK(screen.apply_action("mapfiles:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK_FALSE(screen.map_files().kind().has_value());
    CHECK(logs.warnings().empty());
}

TEST_CASE("the scheme's rules and weapons, left for another tab, come back on the group and value shown", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    const auto tab_key = [&screen, &ui, &update](Key pressed) {
        CHECK(screen.apply_input(KeyChanged{.key = pressed, .down = true}, ui));
        update();
    };
    const auto key = [&screen, &ui, &update](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        for (const std::string& action : ui.take_actions()) {
            CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        }

        update();
        screen.follow_lit_weapon(ui);
        update();
    };

    // The rules' Objects group, with the object count lit: up from it is
    // the objects' own rule, in the group shown.
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("rules:group:objects", ui) == ScreenRequest::NONE);
    update();
    key(Key::DOWN);
    REQUIRE(MenuScreen::focused(ui) == "rule-object-count");
    tab_key(Key::PAGE_DOWN);
    CHECK(screen.page() == MenuPage::REPLAYS);
    tab_key(Key::PAGE_UP);
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-object-count");
    key(Key::UP);
    CHECK(MenuScreen::focused(ui) == "rule-objects");

    // The weapons on their power, with the Bazooka lit: Y steps its power,
    // not its ammo.
    tab_key(Key::ESCAPE);
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    update();
    CHECK(screen.apply_action("weapons:next-value", ui) == ScreenRequest::NONE);
    using wh::assets::SchemeWeapon;
    using wh::match_setup::WeaponValue;
    const auto value = [&screen](WeaponValue shown) {
        return wh::match_setup::weapon_value(screen.choices().scheme.bytes(), SchemeWeapon::BAZOOKA, shown);
    };
    const std::int32_t ammo = value(WeaponValue::AMMO);
    const std::int32_t power = value(WeaponValue::POWER);
    key(Key::RIGHT);
    key(Key::LEFT);
    REQUIRE(MenuScreen::focused(ui) == "weapon-0");
    tab_key(Key::PAGE_UP);
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    tab_key(Key::PAGE_DOWN);
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(MenuScreen::focused(ui) == "weapon-0");
    key(Key::F5);
    CHECK(value(WeaponValue::AMMO) == ammo);
    CHECK(value(WeaponValue::POWER) != power);

    // Opened again from Match setup, they start afresh.
    tab_key(Key::ESCAPE);
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    update();
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
}

TEST_CASE("back on another tab's page goes to the Game tab as it was left, with the Team editor's team", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const auto update = [&ui] { ui.update({.width = WIDE, .height = TALL}); };
    const auto tab_key = [&screen, &ui, &update](Key pressed) {
        CHECK(screen.apply_input(KeyChanged{.key = pressed, .down = true}, ui));
        update();
    };

    CHECK(screen.apply_action("game:teams", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    update();
    CHECK(MenuScreen::focus(ui, "saved-2"));
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    update();
    REQUIRE(screen.page() == MenuPage::TEAM_EDITOR);
    CHECK(screen.apply_action("editor:weapon:up", ui) == ScreenRequest::NONE);
    REQUIRE(screen.team_edit().has_value());
    const wh::game::TeamEdit stepped = screen.team_edit().value();
    CHECK(MenuScreen::focus(ui, "weapon"));
    update();

    const Key leave = GENERATE(Key::PAGE_DOWN, Key::PAGE_UP);
    CAPTURE(leave);
    tab_key(leave);
    CHECK(screen.page() != MenuPage::TEAM_EDITOR);
    tab_key(Key::ESCAPE);
    CHECK(screen.page() == MenuPage::TEAM_EDITOR);
    REQUIRE(screen.team_edit().has_value());
    CHECK(screen.team_edit().value() == stepped);
    CHECK(MenuScreen::focused(ui) == "weapon");

    // Back goes on along its own way.
    tab_key(Key::ESCAPE);
    CHECK(screen.page() == MenuPage::TEAMS);
    CHECK(MenuScreen::focused(ui) == "saved-2");
    tab_key(Key::ESCAPE);
    CHECK(screen.page() == MenuPage::GAME);
}

TEST_CASE("a tab left from the tab bar lights the control lit last on its page again", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    const int width = GENERATE(WIDE, 640);
    CAPTURE(width);
    const auto update = [&ui, width] { ui.update({.width = width, .height = TALL}); };
    // As the app does after each event: the screen follows the lit control.
    const auto follow = [&screen, &ui, &update] {
        update();
        for (const wh::rmlui::ShownText& shown : ui.take_shown()) {
            if (shown.name == "about") {
                screen.follow_lit_control(shown.text, ui);
            }
        }

        screen.follow_focus(ui);
        update();
    };
    const auto key = [&screen, &ui, &follow](Key pressed) {
        if (!screen.apply_input(KeyChanged{.key = pressed, .down = true}, ui)) {
            CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        }

        for (const std::string& action : ui.take_actions()) {
            std::ignore = screen.apply_action(action, ui);
        }

        follow();
    };

    // Match setup with a team, and the team's row lit.
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    list_teams(screen, saved_teams(3), ui);
    follow();
    CHECK(screen.apply_action("saved:0", ui) == ScreenRequest::NONE);
    follow();
    REQUIRE(screen.page() == MenuPage::MATCH_SETUP);
    REQUIRE(MenuScreen::focused(ui) == "team-0");

    // Up to the tab bar, right to Replays, and Enter on it.
    for (int up = 0; up < 8 && !MenuScreen::focused(ui).starts_with("tab-"); ++up) {
        key(Key::UP);
    }

    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    key(Key::RIGHT);
    CHECK(MenuScreen::focused(ui) == "tab-replays");
    key(Key::RETURN);
    CHECK(screen.page() == MenuPage::REPLAYS);
    key(Key::PAGE_UP);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "team-0");

    // The pointer lights the Settings tab, which a click then chooses.
    CHECK(MenuScreen::focus(ui, "tab-settings"));
    follow();
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    follow();
    CHECK(screen.page() == MenuPage::SETTINGS_GENERAL);
    key(Key::PAGE_DOWN);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "team-0");
}

TEST_CASE("the Weapons page draws WA.exe's icons on its tiles, and none once they go", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    // With team weapons on, as no tile is faded.
    CHECK(screen.apply_action("weapons:team", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    const auto draw = [&window, &ui] {
        return wh::testing::draw_offscreen(window.device, window.window, WIDE, TALL,
                                           {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
                                           [&ui](const wh::sdl::CommandBuffer& buffer,
                                                 const wh::sdl::SwapchainTexture& frame) { ui.draw(buffer, frame); });
    };
    constexpr wh::assets::Rgb ICON = wh::assets::test::WEAPON_ICON_COLOUR;
    static constexpr wh::testing::Colour ICON_COLOUR{ICON.red, ICON.green, ICON.blue, 0xFF};
    constexpr auto SIDE = static_cast<std::uint32_t>(wh::assets::test::WEAPON_ICON_PIXELS);
    // The icons drawn whole, squares of their colour an icon's size: how
    // many start on each line down the frame.
    const auto whole_icons = [](const wh::testing::Picture& drawn) {
        const auto lit = [&drawn](std::uint32_t x, std::uint32_t y) {
            return x < drawn.width && y < drawn.height && drawn.at(x, y) == ICON_COLOUR;
        };
        const auto square = [&lit](std::uint32_t left, std::uint32_t top) {
            for (std::uint32_t y = top; y < top + SIDE; ++y) {
                for (std::uint32_t x = left; x < left + SIDE; ++x) {
                    if (!lit(x, y)) {
                        return false;
                    }
                }
            }

            return !lit(left + SIDE, top) && !lit(left, top + SIDE);
        };
        std::map<std::uint32_t, std::size_t> rows;
        for (std::uint32_t y = 0; y < drawn.height; ++y) {
            for (std::uint32_t x = 0; x < drawn.width; ++x) {
                const bool corner = lit(x, y) && (x == 0 || !lit(x - 1, y)) && (y == 0 || !lit(x, y - 1));
                if (corner && square(x, y)) {
                    ++rows[y];
                }
            }
        }

        return rows;
    };
    CHECK(std::ranges::count(draw().pixels, ICON_COLOUR) == 0);

    // Each tile of the six rows the list shows at this size draws its
    // weapon's icon whole, at its size, six to a row.
    constexpr std::size_t TILES_IN_A_ROW = 6;
    constexpr std::size_t ROWS_IN_VIEW = 6;
    wh::app::show_weapon_icons(ui, wh::assets::test::weapon_icons_program());
    ui.update({.width = WIDE, .height = TALL});
    const std::map<std::uint32_t, std::size_t> rows = whole_icons(draw());
    CHECK(rows.size() == ROWS_IN_VIEW);
    for (const auto& [top, icons] : rows) {
        INFO("the row at " << top);
        CHECK(icons == TILES_IN_A_ROW);
    }

    // At the end of the list, so do the super weapons' tiles, in its last
    // rows: six to a row, and the last alone.
    CHECK(MenuScreen::focus(ui, "super-18"));
    ui.update({.width = WIDE, .height = TALL});
    const std::map<std::uint32_t, std::size_t> lower = whole_icons(draw());
    constexpr std::size_t SUPERS = wh::assets::SCHEME_SUPER_WEAPON_COUNT;
    constexpr std::size_t SUPER_ROWS = (SUPERS + TILES_IN_A_ROW - 1) / TILES_IN_A_ROW;
    REQUIRE(lower.size() >= SUPER_ROWS);
    std::size_t supers = 0;
    for (auto row = std::prev(lower.end(), static_cast<std::ptrdiff_t>(SUPER_ROWS)); row != lower.end(); ++row) {
        supers += row->second;
    }

    CHECK(supers == SUPERS);
    CHECK(lower.rbegin()->second == SUPERS % TILES_IN_A_ROW);

    wh::app::show_weapon_icons(ui, {});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(std::ranges::count(draw().pixels, ICON_COLOUR) == 0);
}

namespace {

// The menu on the lobby page, with the models it shows.
MenuScreen lobby_screen(UI& ui) {
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_host_game_model(ui));
    must(wh::app::add_lobby_model(ui));
    ui.update({.width = WIDE, .height = TALL});
    for (const std::string_view action : {"game:join", "join:host", "host:lobby"}) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }
    REQUIRE(screen.page() == MenuPage::LOBBY);
    return screen;
}

// A key pressed and let go on a window of the usual size; where the focus
// is then.
std::string pressed(UI& ui, Key key) {
    CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    ui.update({.width = WIDE, .height = TALL});
    return MenuScreen::focused(ui);
}

// Whether the menu shows the element `id` names.
bool shows(const UI& ui, std::string_view id) { return ui.box("menu", id).has_value(); }

// Match setup's scheme window shows, to save (its box for the name) or to
// delete (its line naming the file).
enum class WindowShown : std::uint8_t {
    NONE,
    SAVE,
    DELETE
};

WindowShown scheme_window_shown(UI& ui) {
    ui.update({.width = WIDE, .height = TALL});
    if (shows(ui, "scheme-name")) {
        return WindowShown::SAVE;
    }

    return shows(ui, "delete-line") ? WindowShown::DELETE : WindowShown::NONE;
}

}  // namespace

TEST_CASE("the lobby's four panels show at once on any window, and Left and Right go between them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);

    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = true},
                                                        {.nick = "Ewa", .host = false, .ready = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .slot = 0},
        {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .slot = 1},
        {.name = "Krety", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .slot = 2},
        {.name = "Pedraki", .owner = "Ola", .colour = 2, .worms = 4, .handicap = 0, .slot = 3},
    };
    const std::vector<wh::wormnet::LobbyChatLine> chat{
        {.kind = wh::wormnet::ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "hello"}};
    wh::rmlui::PageValues values;
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = teams,
                              .can_add = false,
                              .chat = chat,
                              .scheme = {},
                              .map = "Junk",
                              .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                            .error = wh::wormnet::HostedError::NONE,
                                                            .server_message = {},
                                                            .proxy_lost = false,
                                                            .listed_at = {},
                                                            .most_players = 7,
                                                            .open_team = std::nullopt,
                                                            .typed = {},
                                                            .start = {}}};
    wh::app::show_lobby(ui, shown, values);

    // Each panel's rows within the window, side by side: the players', the
    // teams' two columns, then the match's, its last row too.
    const auto [width, height] = GENERATE(std::pair(WIDE, TALL), std::pair(900, 600), std::pair(640, 480));
    CAPTURE(width, height);
    ui.update({.width = width, .height = height});
    std::vector<wh::rmlui::PageBox> boxes;
    for (const std::string_view id :
         {"player-1", "team-2", "team-3", "match-scheme", "match-weapons", "match-rules", "match-map"}) {
        CAPTURE(id);
        const wh::rmlui::PageBox box = ui.box("menu", id).value();
        CHECK(box.left >= 0);
        CHECK(box.top >= 0);
        CHECK(box.left + box.width <= width);
        CHECK(box.top + box.height <= height);
        boxes.push_back(box);
    }
    CHECK(boxes[0].left + boxes[0].width <= boxes[1].left);
    CHECK(boxes[1].left + boxes[1].width <= boxes[2].left);
    CHECK(boxes[2].left + boxes[2].width <= boxes[3].left);
    if (height <= 520) {
        CHECK(boxes[4].left + boxes[4].width <= boxes[5].left);
    } else {
        CHECK(boxes[4].left == boxes[5].left);
        CHECK(boxes[4].top + boxes[4].height <= boxes[5].top);
    }
    // Every Match row's stepper column lines up at the same left and width.
    for (const std::string_view id : {"match-turn-time", "match-round-time", "match-wins", "match-worm-select",
                                      "match-worm-energy", "match-placing-worms", "match-map"}) {
        CAPTURE(id);
        const wh::rmlui::PageBox row_box = ui.box("menu", id).value();
        CHECK(row_box.left == boxes[3].left);
        CHECK(row_box.width == boxes[3].width);
    }
    // Under the ready switch and START, the players' list keeps its first
    // row whole in sight.
    const wh::rmlui::PageBox list = ui.box("menu", "lobby-player-list").value();
    const wh::rmlui::PageBox first = ui.box("menu", "player-0").value();
    CHECK(first.top >= list.top);
    CHECK(first.top + first.height <= list.top + list.height);

    const auto press = [&ui, width, height](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = width, .height = height});
        return MenuScreen::focused(ui);
    };
    // The page opens on its tab, and Down goes to the players.
    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    CHECK(press(Key::DOWN) == "player-0");
    CHECK(press(Key::DOWN) == "player-1");
    CHECK(press(Key::RIGHT) == "team-1");
    CHECK(press(Key::DOWN) == "team-2");
    // Not past the column's last team, nor right of the Match panel.
    CHECK(press(Key::DOWN) == "team-2");
    CHECK(press(Key::UP) == "team-1");
    CHECK(press(Key::UP) == "team-0");
    CHECK(press(Key::RIGHT) == "team-3");
    CHECK(press(Key::DOWN) == "team-3");
    CHECK(press(Key::RIGHT) == "match-scheme");
    // On an open host lobby, Left and Right on Scheme step the scheme instead
    // of leaving it, Enter on Scheme is refused so edits aren't wiped by
    // mistake, and the stepper footer hint follows active steppers; Weapons
    // and All rules stack over Map (or sit side by side on a short window),
    // and Left from Weapons leaves the Match panel.
    CHECK(shows(ui, "lobby-step-hint"));
    std::ignore = ui.take_actions();
    std::ignore = ui.take_sounds();
    CHECK(press(Key::RETURN) == "match-scheme");
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(press(Key::RIGHT) == "match-scheme");
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:scheme:pick:up"});
    CHECK(press(Key::LEFT) == "match-scheme");
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:scheme:pick:down"});
    REQUIRE(MenuScreen::focus(ui, "match-weapons"));
    ui.update({.width = width, .height = height});
    CHECK_FALSE(shows(ui, "lobby-step-hint"));
    CHECK(press(Key::UP) == "match-placing-worms");
    REQUIRE(MenuScreen::focus(ui, "match-weapons"));
    if (height <= 520) {
        CHECK(press(Key::DOWN) == "match-map");
        REQUIRE(MenuScreen::focus(ui, "match-weapons"));
        CHECK(press(Key::RIGHT) == "match-rules");
        CHECK(press(Key::UP) == "match-placing-worms");
        REQUIRE(MenuScreen::focus(ui, "match-rules"));
        CHECK(press(Key::DOWN) == "match-map");
        REQUIRE(MenuScreen::focus(ui, "match-rules"));
        CHECK(press(Key::RIGHT) == "match-rules");
        CHECK(press(Key::LEFT) == "match-weapons");
    } else {
        CHECK(press(Key::RIGHT) == "match-weapons");
        CHECK(press(Key::DOWN) == "match-rules");
        CHECK(press(Key::DOWN) == "match-map");
        REQUIRE(MenuScreen::focus(ui, "match-rules"));
        CHECK(press(Key::RIGHT) == "match-rules");
        CHECK(press(Key::UP) == "match-weapons");
    }
    CHECK(press(Key::LEFT) != "match-weapons");

    // With no teams on an open host lobby, Left from All rules goes to
    // Players when stacked (or to Weapons when folded side by side).
    wh::app::LobbyShown host_no_teams = shown;
    host_no_teams.teams = {};
    wh::app::show_lobby(ui, host_no_teams, values);
    ui.update({.width = width, .height = height});
    REQUIRE(MenuScreen::focus(ui, "match-rules"));
    CHECK(press(Key::LEFT) == (height <= 520 ? "match-weapons" : "player-0"));
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = width, .height = height});
    REQUIRE(MenuScreen::focus(ui, "team-3"));
    CHECK(press(Key::UP) == "tab-game");
    REQUIRE(MenuScreen::focus(ui, "match-scheme"));
    CHECK(press(Key::UP) == "tab-game");
    REQUIRE(MenuScreen::focus(ui, "match-scheme"));
    ui.update({.width = width, .height = height});
    CHECK(shows(ui, "lobby-step-hint"));

    // On a joined player's lobby (read-only Match panel), the stepper hint
    // drops even while focus stays on Scheme, and Left from Scheme goes
    // straight back to Teams, then Players, and with no teams straight to
    // Players.
    wh::app::LobbyShown joined = shown;
    wh::app::LobbyJoin join;
    join.step = wh::protocol::lobby::Step::LOBBY;
    join.nick = "Ewa";
    joined.side = join;
    wh::app::show_lobby(ui, joined, values);
    ui.update({.width = width, .height = height});
    CHECK_FALSE(shows(ui, "match-weapons"));
    CHECK_FALSE(shows(ui, "match-rules"));
    CHECK_FALSE(shows(ui, "lobby-step-hint"));
    REQUIRE(MenuScreen::focus(ui, "match-scheme"));
    std::ignore = ui.take_actions();
    CHECK(press(Key::LEFT) == "team-3");
    CHECK(ui.take_actions().empty());
    CHECK(press(Key::LEFT) == "team-0");
    CHECK(press(Key::LEFT) == "player-0");
    CHECK(press(Key::UP) == "tab-game");

    // With no teams the players and the Match panel are beside each other.
    joined.teams = {};
    wh::app::show_lobby(ui, joined, values);
    ui.update({.width = width, .height = height});
    REQUIRE(MenuScreen::focus(ui, "player-1"));
    CHECK(press(Key::RIGHT) == "match-scheme");
    CHECK(press(Key::LEFT) == "player-0");
    CHECK(logs.warnings().empty());
}

TEST_CASE("the lobby's footer tells about the lit row, and about the game again once none is lit", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .slot = 0}};
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = teams,
                              .can_add = false,
                              .chat = {},
                              .scheme = {},
                              .map = "Junk",
                              .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                            .error = wh::wormnet::HostedError::NONE,
                                                            .server_message = {},
                                                            .proxy_lost = false,
                                                            .listed_at = {},
                                                            .most_players = 7,
                                                            .open_team = std::nullopt,
                                                            .typed = {},
                                                            .start = {}}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});

    // On its tab, the footer says where players find the game; a row lit
    // tells about itself, and back on the tab the footer says it again.
    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    CHECK(shows(ui, "lobby-wormnet-help"));
    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK_FALSE(shows(ui, "lobby-wormnet-help"));
    CHECK(pressed(ui, Key::RIGHT) == "team-0");
    CHECK_FALSE(shows(ui, "lobby-wormnet-help"));
    CHECK(pressed(ui, Key::UP) == "tab-game");
    CHECK(shows(ui, "lobby-wormnet-help"));

    // Hosted directly, it says players connect straight to this computer;
    // listed at a private address, that only players on its network can.
    std::get<wh::app::LobbyHosting>(shown.side).listed_at = "203.0.113.7";
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "lobby-direct-help"));
    CHECK_FALSE(shows(ui, "lobby-wormnet-help"));
    CHECK_FALSE(shows(ui, "lobby-private-help"));
    std::get<wh::app::LobbyHosting>(shown.side).listed_at = "192.168.1.5";
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "lobby-private-help"));
    CHECK_FALSE(shows(ui, "lobby-direct-help"));
    std::get<wh::app::LobbyHosting>(shown.side).listed_at = {};

    // Once the proxy left, the footer says how to let more in instead.
    std::get<wh::app::LobbyHosting>(shown.side).proxy_lost = true;
    wh::app::show_lobby(ui, shown, values);
    REQUIRE(MenuScreen::focus(ui, "match-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(shows(ui, "lobby-help"));
    CHECK(pressed(ui, Key::UP) == "tab-game");
    CHECK(shows(ui, "lobby-help"));
    CHECK_FALSE(shows(ui, "lobby-wormnet-help"));

    // A game shown afresh lights no row's words, as a page closed with a row
    // lit never heard the row lose the focus.
    REQUIRE(MenuScreen::focus(ui, "team-0"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(shows(ui, "lobby-help"));
    values.clear();
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "lobby-help"));
    CHECK(logs.warnings().empty());
}

namespace {

// Intermediate, a team taking the match with two wins, as a lobby holds it.
wh::protocol::lobby::HostedScheme two_wins_scheme() {
    const wh::game::MatchScheme intermediate(wh::assets::test::made_builtin_schemes());
    wh::protocol::lobby::HostedScheme held{.builtin = intermediate.builtin(), .modified = true, .body = {}};
    std::ranges::copy(intermediate.bytes(), held.body.begin());
    held.body[std::to_underlying(wh::assets::SchemeOption::NUMBER_OF_WINS)] = 2;
    return held;
}

}  // namespace

TEST_CASE(
    "between rounds the lobby page shows the round's banner over the teams, and the host's START over Back "
    "to the lobby",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);

    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false, .back = true},
                                                        {.nick = "Ewa", .host = false, .ready = true, .back = true},
                                                        {.nick = "Zoe", .host = false, .ready = false, .back = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .wins = 1, .slot = 0},
        {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .wins = 0, .slot = 1},
        {.name = "Krety", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .wins = 1, .slot = 2},
        {.name = "Pedraki", .owner = "Zoe", .colour = 2, .worms = 4, .handicap = 0, .wins = 0, .slot = 3},
    };
    const std::vector<wh::wormnet::LobbyChatLine> chat{
        {.kind = wh::wormnet::ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "gg"}};
    wh::rmlui::PageValues values;
    wh::app::LobbyShown shown{
        .name = "Ola's game",
        .room = "#AnythingGoes",
        .host = "Ola",
        .players = players,
        .teams = teams,
        .can_add = false,
        .chat = chat,
        .scheme = two_wins_scheme(),
        .map = "Junk",
        .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::STARTED,
                                      .error = wh::wormnet::HostedError::NONE,
                                      .server_message = {},
                                      .proxy_lost = false,
                                      .listed_at = {},
                                      .most_players = 7,
                                      .open_team = std::nullopt,
                                      .typed = {},
                                      .start = {},
                                      .stage = wh::protocol::lobby::HostStage::END_SCREEN},
        .rounds = wh::app::LobbyRounds{.match_over = false,
                                       .played = {.count = 1,
                                                  .last = {.end = wh::protocol::lobby::RoundEnd::NEXT_ROUND,
                                                           .winner_alliance = 0,
                                                           .counted = true}},
                                       .can_go_back = false,
                                       .too_old = {},
                                       .ready_takes = false,
                                       .can_start = false}};
    wh::app::show_lobby(ui, shown, values);

    // Each check of where things are runs on each of these windows, on one
    // page loaded once; the keys only on the first.
    constexpr std::array<std::pair<int, int>, 3> WINDOWS{std::pair(WIDE, TALL), std::pair(900, 600),
                                                         std::pair(640, 480)};
    int width = WIDE;
    int height = TALL;
    const auto on_each_window = [&](const auto& check) {
        for (const auto& [window_width, window_height] : WINDOWS) {
            width = window_width;
            height = window_height;
            CAPTURE(width, height);
            ui.update({.width = width, .height = height});
            check();
        }

        width = WIDE;
        height = TALL;
        ui.update({.width = width, .height = height});
    };
    const auto box = [&ui, &width, &height](std::string_view id) {
        CAPTURE(id);
        const wh::rmlui::PageBox found = ui.box("menu", id).value();
        CHECK(found.left >= 0);
        CHECK(found.top >= 0);
        CHECK(found.left + found.width <= width);
        CHECK(found.top + found.height <= height);
        return found;
    };

    // The banner, the teams under it, the host's ready switch, START and Back
    // to the lobby under the players, and the Match panel's lock line, within
    // the window.
    on_each_window([&] {
        const wh::rmlui::PageBox banner = box("lobby-banner-title");
        CHECK(banner.top + banner.height <= box("team-0").top);
        std::ignore = box("lobby-banner-score");
        std::ignore = box("team-3");
        const wh::rmlui::PageBox ready = box("lobby-ready");
        const wh::rmlui::PageBox start = box("lobby-start");
        CHECK(ready.top + ready.height <= start.top);
        CHECK(start.top + start.height <= box("lobby-back").top);
        std::ignore = box("match-map");
        std::ignore = box("lobby-lock-line");
        std::ignore = box("lobby-say");
        // The status line goes.
        CHECK_FALSE(shows(ui, "lobby-sending"));
    });

    // Down from the players' last row goes to the ready switch, START, and
    // on to Back to the lobby; Up goes back. The footer tells of each.
    const auto press = [&ui, &width, &height](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = width, .height = height});
        return MenuScreen::focused(ui);
    };
    REQUIRE(MenuScreen::focus(ui, "player-2"));
    CHECK(press(Key::DOWN) == "lobby-ready");
    CHECK(shows(ui, "lobby-host-round-ready-help"));
    CHECK_FALSE(shows(ui, "lobby-ready-help"));
    CHECK_FALSE(shows(ui, "lobby-round-ready-help"));
    CHECK(press(Key::DOWN) == "lobby-start");
    CHECK(shows(ui, "lobby-start-help"));
    CHECK(press(Key::DOWN) == "lobby-back");
    CHECK(shows(ui, "lobby-back-help"));
    CHECK(press(Key::UP) == "lobby-start");
    CHECK(press(Key::UP) == "lobby-ready");
    CHECK(press(Key::UP) == "player-2");
    CHECK(press(Key::RIGHT) == "team-2");
    CHECK(shows(ui, "lobby-round-team-help"));
    // The places only show: no team's controls open under them.
    CHECK(ui.apply(KeyChanged{.key = Key::RETURN, .down = true}));
    CHECK(ui.apply(KeyChanged{.key = Key::RETURN, .down = false}));
    CHECK(ui.take_actions().empty());

    // A joined player's end screen: its ready switch under the players, no
    // START, no Back to the lobby, and Say.
    const std::variant<wh::app::LobbyHosting, wh::app::LobbyJoin> hosting = shown.side;
    shown.side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::END_SCREEN,
                                    .end = wh::protocol::lobby::End::NONE,
                                    .nick = "Ewa",
                                    .typed = {},
                                    .ready_takes = false,
                                    .start_pending = false,
                                    .password_asked = false,
                                    .password = {},
                                    .password_left_ms = std::nullopt,
                                    .password_sent = false,
                                    .country = {}};
    wh::app::show_lobby(ui, shown, values);
    on_each_window([&] {
        std::ignore = box("lobby-ready");
        CHECK_FALSE(shows(ui, "lobby-start"));
        CHECK_FALSE(shows(ui, "lobby-back"));
        CHECK(shows(ui, "lobby-say"));
    });
    REQUIRE(MenuScreen::focus(ui, "player-2"));
    CHECK(press(Key::DOWN) == "lobby-ready");
    CHECK(shows(ui, "lobby-round-ready-help"));
    CHECK_FALSE(shows(ui, "lobby-joined-ready-help"));
    CHECK_FALSE(shows(ui, "lobby-host-round-ready-help"));

    // The host's once the match is over: START's longer words stay within
    // it, on a narrow window on two lines, and on a wider one keep room at
    // its ends.
    shown.side = hosting;
    std::get<wh::app::LobbyHosting>(shown.side).stage = wh::protocol::lobby::HostStage::MATCH_OVER;
    shown.rounds->match_over = true;
    wh::app::show_lobby(ui, shown, values);
    on_each_window([&] {
        const wh::rmlui::PageBox button = box("lobby-start");
        const wh::rmlui::PageBox words = box("lobby-start-words");
        CHECK(words.left >= button.left);
        CHECK(words.left + words.width <= button.left + button.width);
        CHECK(words.top >= button.top);
        CHECK(words.top + words.height <= button.top + button.height);
        if (width == WIDE) {
            const int room = button.width / 10;
            CHECK(words.left >= button.left + room);
            CHECK(words.left + words.width <= button.left + button.width - room);
        } else {
            // Two lines of its 18dp words, a dp a pixel on a window this
            // small.
            constexpr int TWO_LINES = 2 * 18;
            CHECK(words.height >= TWO_LINES);
        }
    });

    CHECK(logs.warnings().empty());
}

TEST_CASE("between rounds back on the lobby asks before the game closes, and back again or CANCEL keeps it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false, .back = true},
                                                        {.nick = "Ewa", .host = false, .ready = true, .back = true}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .wins = 1, .slot = 0},
        {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .wins = 0, .slot = 1}};
    wh::rmlui::PageValues values;
    wh::app::LobbyShown shown{
        .name = "Ola's game",
        .room = "#AnythingGoes",
        .host = "Ola",
        .players = players,
        .teams = teams,
        .can_add = false,
        .chat = {},
        .scheme = two_wins_scheme(),
        .map = "Junk",
        .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::STARTED,
                                      .error = wh::wormnet::HostedError::NONE,
                                      .server_message = {},
                                      .proxy_lost = false,
                                      .listed_at = {},
                                      .most_players = 7,
                                      .open_team = std::nullopt,
                                      .typed = {},
                                      .start = {},
                                      .stage = wh::protocol::lobby::HostStage::END_SCREEN},
        .rounds = wh::app::LobbyRounds{.match_over = false,
                                       .played = {.count = 1,
                                                  .last = {.end = wh::protocol::lobby::RoundEnd::NEXT_ROUND,
                                                           .winner_alliance = 0,
                                                           .counted = true}},
                                       .can_go_back = true,
                                       .too_old = {},
                                       .ready_takes = true,
                                       .can_start = false}};
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    // What the page asks for goes to the menu, as the app has it do; where
    // the focus is then.
    const auto carried_out = [&] {
        for (const std::string& action : ui.take_actions()) {
            CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        }

        ui.update({.width = WIDE, .height = TALL});
        screen.follow_focus(ui);
        return MenuScreen::focused(ui);
    };
    const auto enter = [&] {
        std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
        std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
        return carried_out();
    };
    const auto back = [&](const Event& down, const Event& up) {
        CHECK(screen.apply_input(down, ui));
        CHECK(screen.apply_input(up, ui));
        ui.update({.width = WIDE, .height = TALL});
        screen.follow_focus(ui);
        return MenuScreen::focused(ui);
    };
    const KeyChanged escape_down{.key = Key::ESCAPE, .down = true};
    const KeyChanged escape_up{.key = Key::ESCAPE, .down = false};
    const ActionChanged b_down{.action = UIAction::BACK, .down = true};
    const ActionChanged b_up{.action = UIAction::BACK, .down = false};
    const auto asks = [&ui] { return shows(ui, "lobby-leave-title"); };

    // While back doesn't ask, the window's buttons do nothing.
    CHECK(screen.apply_action("lobby:leave", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("lobby:stay", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK_FALSE(asks());

    // Back shows the window, lit on CANCEL, with a click; the foot's hints
    // but back's go.
    screen.ask_before_leaving(true, ui);
    REQUIRE(MenuScreen::focus(ui, "player-1"));
    std::ignore = screen.take_sounds();
    CHECK(back(escape_down, escape_up) == "lobby-leave-stay");
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(asks());
    CHECK(shows(ui, "lobby-stay-help"));
    CHECK(shows(ui, "lobby-leave-cancel"));
    CHECK_FALSE(shows(ui, "lobby-chat-hint"));
    CHECK_FALSE(shows(ui, "lobby-start-hint"));
    CHECK_FALSE(shows(ui, "lobby-help"));
    for (const std::string_view id : {"lobby-leave-stay", "lobby-leave-go"}) {
        CAPTURE(id);
        const wh::rmlui::PageBox button = ui.box("menu", id).value();
        CHECK(button.left >= 0);
        CHECK(button.top >= 0);
        CHECK(button.left + button.width <= WIDE);
        CHECK(button.top + button.height <= TALL);
    }

    // The arrows stay in the window, and the menu's other keys do nothing.
    CHECK(pressed(ui, Key::UP) == "lobby-leave-stay");
    CHECK(pressed(ui, Key::DOWN) == "lobby-leave-stay");
    CHECK(pressed(ui, Key::LEFT) == "lobby-leave-stay");
    CHECK(pressed(ui, Key::RIGHT) == "lobby-leave-go");
    CHECK(shows(ui, "lobby-close-help"));
    CHECK_FALSE(shows(ui, "lobby-leave-help"));
    CHECK(pressed(ui, Key::RIGHT) == "lobby-leave-go");
    CHECK(pressed(ui, Key::UP) == "lobby-leave-go");
    CHECK(pressed(ui, Key::DOWN) == "lobby-leave-go");
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.take_sounds().empty());

    // Back again puts it away, with a click, and the player's row is lit
    // again; B asks as Escape does, and CANCEL puts it away too.
    CHECK(back(escape_down, escape_up) == "player-1");
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK_FALSE(asks());
    CHECK(shows(ui, "lobby-chat-hint"));
    CHECK(back(b_down, b_up) == "lobby-leave-stay");
    CHECK(asks());
    CHECK(enter() == "player-1");
    CHECK_FALSE(asks());
    CHECK(screen.page() == MenuPage::LOBBY);

    // Once back doesn't ask, as the next round starts, the window goes.
    CHECK(back(escape_down, escape_up) == "lobby-leave-stay");
    screen.ask_before_leaving(false, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(asks());
    CHECK(MenuScreen::focused(ui) == "player-1");

    // Left for another tab, it goes as well; and there back goes to the
    // lobby, as ever, and asks nothing.
    screen.ask_before_leaving(true, ui);
    CHECK(back(escape_down, escape_up) == "lobby-leave-stay");
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    screen.ask_before_leaving(true, ui);
    std::ignore = back(escape_down, escape_up);
    REQUIRE(screen.page() == MenuPage::LOBBY);
    CHECK_FALSE(asks());

    // A joined player's window says it leaves; and its second button
    // leaves, as back did before.
    shown.side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::END_SCREEN,
                                    .end = wh::protocol::lobby::End::NONE,
                                    .nick = "Ewa",
                                    .typed = {},
                                    .ready_takes = false,
                                    .start_pending = false,
                                    .password_asked = false,
                                    .password = {},
                                    .password_left_ms = std::nullopt,
                                    .password_sent = false,
                                    .country = {}};
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focus(ui, "player-1"));
    CHECK(back(escape_down, escape_up) == "lobby-leave-stay");
    CHECK(pressed(ui, Key::RIGHT) == "lobby-leave-go");
    CHECK(shows(ui, "lobby-leave-help"));
    CHECK_FALSE(shows(ui, "lobby-close-help"));
    std::ignore = screen.take_sounds();
    std::ignore = enter();
    CHECK(screen.page() == MenuPage::JOIN_GAME);
    CHECK(screen.take_sounds().empty());
    CHECK(screen.apply_action("host:lobby", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::LOBBY);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(asks());
    CHECK(logs.warnings().empty());
}

TEST_CASE("the lobby's footer follows the lit team as it changes under it: brought in, and into a round over",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false, .back = true},
                                                        {.nick = "Ewa", .host = false, .ready = false, .back = true}};
    const std::vector<wh::wormnet::LobbyTeamRow> hosts_team{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .wins = 0, .slot = 0}};
    const std::vector<wh::wormnet::LobbyTeamRow> both_teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .wins = 1, .slot = 0},
        {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .wins = 0, .slot = 1}};
    const auto joined = [](wh::protocol::lobby::Step step) {
        return wh::app::LobbyJoin{.step = step,
                                  .end = wh::protocol::lobby::End::NONE,
                                  .nick = "Ewa",
                                  .typed = {},
                                  .ready_takes = true,
                                  .start_pending = false,
                                  .password_asked = false,
                                  .password = {},
                                  .password_left_ms = std::nullopt,
                                  .password_sent = false,
                                  .country = {}};
    };
    wh::rmlui::PageValues values;
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = hosts_team,
                              .can_add = true,
                              .chat = {},
                              .scheme = two_wins_scheme(),
                              .map = "Junk",
                              .side = joined(wh::protocol::lobby::Step::LOBBY)};
    const auto shown_again = [&] {
        wh::app::show_lobby(ui, shown, values);
        ui.update({.width = WIDE, .height = TALL});
    };
    shown_again();

    // Add your team lit, Ewa's team comes into its place: the footer tells
    // that a press takes it back.
    REQUIRE(MenuScreen::focus(ui, "team-1"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(shows(ui, "lobby-own-team-hint"));
    shown.teams = both_teams;
    shown.can_add = false;
    shown_again();
    REQUIRE(MenuScreen::focused(ui) == "team-1");
    CHECK(shows(ui, "lobby-own-team-help"));
    CHECK(shows(ui, "lobby-own-team-hint"));

    // The round over, the team is one in the match, which no press takes
    // back.
    shown.side = joined(wh::protocol::lobby::Step::END_SCREEN);
    shown.rounds = wh::app::LobbyRounds{
        .match_over = false,
        .played = {.count = 1,
                   .last = {.end = wh::protocol::lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true}},
        .can_go_back = false,
        .too_old = {}};
    shown_again();
    REQUIRE(MenuScreen::focused(ui) == "team-1");
    CHECK(shows(ui, "lobby-round-team-help"));
    CHECK_FALSE(shows(ui, "lobby-own-team-help"));
    CHECK_FALSE(shows(ui, "lobby-own-team-hint"));
    CHECK(logs.warnings().empty());
}

namespace {

// The lobby of Ola's game, with Ola's team and `chat` in it, on a window of
// the usual size.
void show_ola_lobby(UI& ui, std::span<const wh::wormnet::LobbyChatLine> chat = {}) {
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .slot = 0}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui,
                        {.name = "Ola's game",
                         .room = "#AnythingGoes",
                         .host = "Ola",
                         .players = players,
                         .teams = teams,
                         .can_add = false,
                         .chat = chat,
                         .scheme = {},
                         .map = "Junk",
                         .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                       .error = wh::wormnet::HostedError::NONE,
                                                       .server_message = {},
                                                       .proxy_lost = false,
                                                       .listed_at = {},
                                                       .most_players = 7,
                                                       .open_team = std::nullopt,
                                                       .typed = {},
                                                       .start = {}}},
                        values);
    ui.update({.width = WIDE, .height = TALL});
}

}  // namespace

TEST_CASE("Y or F5 on the lobby goes to Say, Enter sends its line, and Back goes back to the control lit before",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    show_ola_lobby(ui);
    // What the page asks for goes to the menu, which follows the focus, as
    // the app has it do; where the focus is then.
    const auto carried_out = [&] {
        for (const std::string& action : ui.take_actions()) {
            CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
        }

        ui.update({.width = WIDE, .height = TALL});
        screen.follow_focus(ui);
        return MenuScreen::focused(ui);
    };
    const auto key = [&](Key pressed) {
        std::ignore = ui.apply(KeyChanged{.key = pressed, .down = true});
        std::ignore = ui.apply(KeyChanged{.key = pressed, .down = false});
        return carried_out();
    };
    const auto back = [&](const Event& down, const Event& up) {
        CHECK(screen.apply_input(down, ui));
        CHECK(screen.apply_input(up, ui));
        ui.update({.width = WIDE, .height = TALL});
        screen.follow_focus(ui);
        return MenuScreen::focused(ui);
    };
    const auto click_on = [&](std::string_view id) {
        const std::optional<wh::rmlui::PageBox> box = ui.box("menu", id);
        REQUIRE(box.has_value());
        std::ignore = click(ui, static_cast<float>(box->left) + (static_cast<float>(box->width) / 2.0F),
                            static_cast<float>(box->top) + (static_cast<float>(box->height) / 2.0F));
        return carried_out();
    };
    // While Say is lit, the footer tells how to say a line and that Back
    // leaves the chat, and Chat's hint goes; away from it, as before.
    const auto footer_on_say = [&](bool on) {
        CHECK(shows(ui, "lobby-say-help") == on);
        CHECK(shows(ui, "lobby-leave-say") == on);
        CHECK(shows(ui, "lobby-chat-hint") == !on);
    };
    const KeyChanged escape_down{.key = Key::ESCAPE, .down = true};
    const KeyChanged escape_up{.key = Key::ESCAPE, .down = false};

    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK(pressed(ui, Key::RIGHT) == "team-0");
    footer_on_say(false);
    CHECK(key(Key::F5) == "lobby-say");
    CHECK(ui.text_field_focused());
    CHECK_FALSE(shows(ui, "lobby-wormnet-help"));
    footer_on_say(true);

    // The keys type there, F5 too presses nothing, and Enter sends the line.
    CHECK(ui.apply(TextTyped{.text = "gg"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:say:gg"});
    CHECK(key(Key::F5) == "lobby-say");
    // Asked for again while Say is lit, the focus stays, and Back still goes
    // to the team.
    CHECK(screen.apply_action("lobby:chat", ui) == ScreenRequest::NONE);
    CHECK(MenuScreen::focused(ui) == "lobby-say");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:send:gg"});
    CHECK(MenuScreen::focused(ui) == "lobby-say");

    // Escape goes back to the team, with a hover's sound, the game kept;
    // from the tab, to the tab.
    std::ignore = screen.take_sounds();
    CHECK(back(escape_down, escape_up) == "team-0");
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::HOVER});
    CHECK(screen.page() == MenuPage::LOBBY);
    footer_on_say(false);
    CHECK(pressed(ui, Key::UP) == "tab-game");
    CHECK(key(Key::F5) == "lobby-say");
    CHECK(back(ActionChanged{.action = UIAction::BACK, .down = true},
               ActionChanged{.action = UIAction::BACK, .down = false}) == "tab-game");
    CHECK(shows(ui, "lobby-wormnet-help"));
    CHECK(screen.page() == MenuPage::LOBBY);

    // Left by a click and gone into again by one, Say goes back to the tab,
    // not to the team lit as F5 went there.
    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK(pressed(ui, Key::RIGHT) == "team-0");
    CHECK(key(Key::F5) == "lobby-say");
    CHECK(click_on("player-0") == "player-0");
    CHECK(click_on("lobby-say") == "lobby-say");
    CHECK(back(escape_down, escape_up) == "tab-game");

    // Gone into by a click, Say goes back to the tab; and from the page,
    // Escape goes back as ever.
    REQUIRE(MenuScreen::focus(ui, "lobby-say"));
    CHECK(back(escape_down, escape_up) == "tab-game");
    CHECK(back(escape_down, escape_up) != "lobby-say");
    CHECK(screen.page() == MenuPage::JOIN_GAME);
    CHECK(logs.warnings().empty());
}

TEST_CASE("the lobby's Say takes as much as WA.exe's chat box, typed or pasted", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    show_ola_lobby(ui);
    REQUIRE(MenuScreen::focus(ui, "lobby-say"));

    // A line pasted in whole stops at the box's length, and a key typed
    // after it adds nothing.
    const std::string most(wh::protocol::lobby::CHAT_BOX_LENGTH, 'x');
    CHECK(ui.apply(TextTyped{.text = most + "yz"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:say:" + most});
    std::ignore = ui.apply(TextTyped{.text = "!"});
    CHECK(ui.take_actions().empty());
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:send:" + most});

    // Typed to the end a key at a time, the last fills it.
    CHECK(ui.apply(TextTyped{.text = most.substr(1)}));
    CHECK(ui.apply(TextTyped{.text = "y"}));
    std::ignore = ui.apply(TextTyped{.text = "z"});
    CHECK(ui.take_actions() ==
          std::vector<std::string>{"lobby:say:" + most.substr(1), "lobby:say:" + most.substr(1) + "y"});
    CHECK(logs.warnings().empty());
}

TEST_CASE("the lobby's chat marks a line said to the host, and names whom the host's own private line went to",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    using wh::wormnet::ChatKind;
    const std::vector<wh::wormnet::LobbyChatLine> chat{
        {.kind = ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "hello"},
        {.kind = ChatKind::PRIVATE, .from = "Ewa", .to = "", .text = "psst"},
        {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "Bartholomew", .text = "later"},
        {.kind = ChatKind::SENT_PRIVATE, .from = "Ola", .to = "", .text = "Ewa hi"},
    };
    show_ola_lobby(ui, chat);

    // A line to everyone is marked neither way.
    CHECK_FALSE(shows(ui, "chat-to-you-0"));
    CHECK_FALSE(shows(ui, "chat-to-0"));
    // Ewa's line to the host says so.
    CHECK(shows(ui, "chat-to-you-1"));
    CHECK_FALSE(shows(ui, "chat-to-1"));
    // The host's own names the player, a name longer than "you"; one sent
    // with two spaces, to nobody, names none.
    CHECK_FALSE(shows(ui, "chat-to-you-2"));
    const std::optional<wh::rmlui::PageBox> to_you = ui.box("menu", "chat-to-you-1");
    const std::optional<wh::rmlui::PageBox> to_player = ui.box("menu", "chat-to-2");
    const std::optional<wh::rmlui::PageBox> to_nobody = ui.box("menu", "chat-to-3");
    REQUIRE(to_you.has_value());
    REQUIRE(to_player.has_value());
    REQUIRE(to_nobody.has_value());
    CHECK(to_player.value().width > to_you.value().width);
    CHECK(to_nobody.value().width < to_you.value().width);
    CHECK(logs.warnings().empty());
}

TEST_CASE("the tabs lead down to the lobby's players only while it lists one", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    // A game that didn't open lists nobody.
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui,
                        {.name = "Ola's game",
                         .room = "#AnythingGoes",
                         .host = "Ola",
                         .players = {},
                         .teams = {},
                         .can_add = false,
                         .chat = {},
                         .scheme = {},
                         .map = "Junk",
                         .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::FAILED,
                                                       .error = wh::wormnet::HostedError::PROXY_UNREACHABLE,
                                                       .server_message = {},
                                                       .proxy_lost = false,
                                                       .listed_at = {},
                                                       .most_players = 7,
                                                       .open_team = std::nullopt,
                                                       .typed = {},
                                                       .start = {}}},
                        values);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    CHECK_FALSE(shows(ui, "player-0"));
    CHECK(pressed(ui, Key::DOWN) == "match-scheme");
    CHECK(logs.warnings().empty());
}

TEST_CASE("Add your team opens the saved teams over the lobby, which says which can go in, and back goes to the lobby",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false},
                                                        {.nick = "Ewa", .host = false, .ready = false}};
    std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "2-UP", .owner = "Ewa", .colour = 0, .worms = 3, .handicap = 0, .slot = 0}};
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = std::nullopt,
                              .host = "Ola",
                              .players = players,
                              .teams = teams,
                              .can_add = true,
                              .chat = {},
                              .scheme = {},
                              .map = "Junk",
                              .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                            .error = wh::wormnet::HostedError::NONE,
                                                            .server_message = {},
                                                            .proxy_lost = false,
                                                            .listed_at = {},
                                                            .most_players = 7,
                                                            .open_team = std::nullopt,
                                                            .typed = {},
                                                            .start = {}}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    screen.follow_lobby_teams(std::vector(teams), ui);
    CHECK(screen.holds_lobby());
    const auto key = [&ui, &screen](Key pressed) {
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = pressed, .down = false}));
        std::vector<std::string> actions = ui.take_actions();
        for (const std::string& action : actions) {
            std::ignore = screen.apply_action(action, ui);
        }

        ui.update({.width = WIDE, .height = TALL});
        return actions;
    };

    // Below the player's team is Add your team, which opens the saved teams.
    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK(pressed(ui, Key::RIGHT) == "team-0");
    CHECK(pressed(ui, Key::DOWN) == "team-1");
    CHECK(shows(ui, "team-1"));
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:add-team"});
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(screen.holds_lobby());
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");
    CHECK(screen.saved_teams().size() == 3);

    // The player's 2-UP keeps the host's out; a 3-UP brought meanwhile too.
    CHECK(key(Key::DOWN).empty());
    CHECK(key(Key::RETURN).empty());
    teams.push_back({.name = "3-UP", .owner = "Ewa", .colour = 0, .worms = 3, .handicap = 0, .slot = 1});
    screen.follow_lobby_teams(std::vector(teams), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::DOWN).empty());
    CHECK(key(Key::RETURN).empty());

    // Edit team opens nothing over the lobby, and the 1-UP chosen is the
    // app's to bring: the screen adds it to no match.
    CHECK(key(Key::UP).empty());
    CHECK(key(Key::UP).empty());
    CHECK(MenuScreen::focused(ui) == "saved-0");
    CHECK(screen.apply_action("editor:open", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(key(Key::RETURN) == std::vector<std::string>{"saved:0"});
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(screen.choices().teams.teams().empty());

    // Refused, it stays, and says so.
    std::ignore = screen.take_sounds();
    screen.team_brought(std::nullopt, ui);
    CHECK(screen.page() == MenuPage::ADD_TEAM);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});

    // Brought, it takes the lobby's third place, and the lobby shows again
    // with it lit.
    teams.push_back({.name = "1-UP", .owner = "Ola", .colour = 1, .worms = 3, .handicap = 0, .slot = 2});
    shown.teams = teams;
    wh::app::show_lobby(ui, shown, values);
    screen.follow_lobby_teams(std::vector(teams), ui);
    screen.team_brought(2U, ui);
    CHECK(screen.page() == MenuPage::LOBBY);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "team-2");
    // Brought or refused again, it does nothing off Add a team.
    std::ignore = screen.take_sounds();
    screen.team_brought(0U, ui);
    screen.team_brought(std::nullopt, ui);
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.take_sounds().empty());

    // Back from Add a team is back on Add your team, now in the right
    // column.
    REQUIRE(MenuScreen::focus(ui, "team-3"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(key(Key::RETURN) == std::vector<std::string>{"match:add-team"});
    REQUIRE(screen.page() == MenuPage::ADD_TEAM);
    list_teams(screen, saved_teams(3), ui);
    // Every saved team is in the lobby, and the first row is lit.
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-0");
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.page() == MenuPage::LOBBY);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "team-3");
    CHECK(logs.warnings().empty());
}

TEST_CASE("Add your team over a lobby lights the first saved team not in the lobby yet", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    // The lobby has the first saved team's name in it, and the match none:
    // the lit row follows the lobby.
    std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "1-UP", .owner = "Ewa", .colour = 0, .worms = 3, .handicap = 0, .slot = 0}};
    screen.follow_lobby_teams(std::vector(teams), ui);
    REQUIRE(screen.holds_lobby());
    CHECK(screen.apply_action("match:add-team", ui) == ScreenRequest::LIST_SAVED_TEAMS);
    REQUIRE(screen.page() == MenuPage::ADD_TEAM);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-1");

    // With the second in the lobby too, the third.
    teams.push_back({.name = "2-UP", .owner = "Ewa", .colour = 1, .worms = 3, .handicap = 0, .slot = 1});
    screen.follow_lobby_teams(std::vector(teams), ui);
    list_teams(screen, saved_teams(3), ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "saved-2");
    CHECK(logs.warnings().empty());
}

namespace {

// The lobby on a `width` by `height` window, with a team open: its controls
// show under the teams, Say too, and Up and Down go between them and its row.
void check_open_team(int width, int height) {
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false},
                                                        {.nick = "Ewa", .host = false, .ready = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 3, .handicap = 0, .slot = 0},
        {.name = "Glisty", .owner = "Ewa", .colour = 1, .worms = 3, .handicap = 0, .slot = 1},
        {.name = "Krety", .owner = "Ewa", .colour = 1, .worms = 3, .handicap = 0, .slot = 2},
        {.name = "Pedraki", .owner = "Ola", .colour = 0, .worms = 3, .handicap = 0, .slot = 3}};
    const std::vector<wh::wormnet::LobbyChatLine> chat{
        {.kind = wh::wormnet::ChatKind::EVERYONE, .from = "Ewa", .to = "", .text = "hello"}};
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = teams,
                              .can_add = true,
                              .chat = chat,
                              .scheme = {},
                              .map = "Junk",
                              .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                            .error = wh::wormnet::HostedError::NONE,
                                                            .server_message = {},
                                                            .proxy_lost = false,
                                                            .listed_at = {},
                                                            .most_players = 7,
                                                            .open_team = std::size_t{1},
                                                            .typed = {},
                                                            .start = {}}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui, shown, values);
    screen.follow_lobby_teams(std::vector(teams), ui);

    // The controls under both columns, and the Chat panel's Say still in the
    // window.
    CAPTURE(width, height);
    ui.update({.width = width, .height = height});
    const wh::rmlui::PageBox column = ui.box("menu", "team-2").value();
    for (const std::string_view id :
         {"lobby-team-colour", "lobby-team-worms", "lobby-team-handicap", "lobby-team-remove", "lobby-say"}) {
        CAPTURE(id);
        const wh::rmlui::PageBox box = ui.box("menu", id).value();
        CHECK(box.left >= 0);
        CHECK(box.top >= 0);
        CHECK(box.left + box.width <= width);
        CHECK(box.top + box.height <= height);
    }
    CHECK(ui.box("menu", "lobby-team-colour").value().top >= column.top + column.height);

    const auto press = [&ui, width, height](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
        ui.update({.width = width, .height = height});
        return MenuScreen::focused(ui);
    };
    // Down from each column's last row is the open team's Colour, and Up
    // from it its row.
    REQUIRE(MenuScreen::focus(ui, "team-1"));
    CHECK(press(Key::DOWN) == "team-2");
    CHECK(press(Key::DOWN) == "lobby-team-colour");
    CHECK(press(Key::DOWN) == "lobby-team-worms");
    CHECK(press(Key::DOWN) == "lobby-team-handicap");
    CHECK(press(Key::DOWN) == "lobby-team-remove");
    CHECK(press(Key::UP) == "lobby-team-handicap");
    CHECK(press(Key::UP) == "lobby-team-worms");
    CHECK(press(Key::UP) == "lobby-team-colour");
    CHECK(press(Key::UP) == "team-1");
    REQUIRE(MenuScreen::focus(ui, "team-4"));
    CHECK(press(Key::DOWN) == "lobby-team-colour");

    // With none open the controls go, and Down stays on a column's last.
    std::get<wh::app::LobbyHosting>(shown.side).open_team = std::nullopt;
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = width, .height = height});
    CHECK_FALSE(shows(ui, "lobby-team-colour"));
    REQUIRE(MenuScreen::focus(ui, "team-2"));
    CHECK(press(Key::DOWN) == "team-2");
    CHECK(logs.warnings().empty());
}

}  // namespace

TEST_CASE("a lobby team's controls show under the teams, and Up and Down go between them and its row", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const auto [width, height] = GENERATE(std::pair(WIDE, TALL), std::pair(900, 600));
    check_open_team(width, height);
}

TEST_CASE("a lobby team's controls and Say fit a 640x480 window too", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    constexpr int SMALL_WIDE = 640;
    constexpr int SMALL_TALL = 480;
    check_open_team(SMALL_WIDE, SMALL_TALL);
}

TEST_CASE("Down from the lobby's last player goes to the ready switch and on to START, and Up comes back", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    const MenuScreen screen = lobby_screen(ui);
    show_ola_lobby(ui);
    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK(pressed(ui, Key::DOWN) == "lobby-ready");
    CHECK(pressed(ui, Key::DOWN) == "lobby-start");
    CHECK(pressed(ui, Key::UP) == "lobby-ready");
    CHECK(pressed(ui, Key::UP) == "player-0");

    // A press on either asks for its action, as X and Menu do.
    CHECK(pressed(ui, Key::DOWN) == "lobby-ready");
    std::ignore = ui.take_actions();
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{std::string(wh::app::READY_ACTION)});
    CHECK(pressed(ui, Key::DOWN) == "lobby-start");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{std::string(wh::app::START_ACTION)});
    CHECK(logs.warnings().empty());
}

TEST_CASE(
    "the lobby's password window takes the focus in its box as the host asks, keeps the arrows, and CANCEL "
    "leaves the game",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_lobby_model(ui));
    ui.update({.width = WIDE, .height = TALL});
    for (const std::string_view action : {"game:join", "host:lobby"}) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }
    REQUIRE(screen.page() == MenuPage::LOBBY);
    wh::rmlui::PageValues values;
    const auto join = [&](bool asked, std::optional<std::int64_t> left_ms = 30000) {
        wh::app::show_lobby(ui,
                            {.name = "Elite only",
                             .room = "#PartyTime",
                             .host = "Nemo",
                             .players = {},
                             .teams = {},
                             .can_add = false,
                             .chat = {},
                             .scheme = {},
                             .map = "",
                             .side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::JOINING,
                                                        .end = wh::protocol::lobby::End::NONE,
                                                        .nick = "Ewa",
                                                        .typed = {},
                                                        .ready_takes = false,
                                                        .start_pending = false,
                                                        .password_asked = asked,
                                                        .password = {},
                                                        .password_left_ms = left_ms,
                                                        .password_sent = false,
                                                        .country = "DE"}},
                            values);
        screen.follow_password_window({.shown = asked, .left_ms = left_ms}, ui);
        ui.update({.width = WIDE, .height = TALL});
    };

    join(false);
    CHECK_FALSE(shows(ui, "lobby-password"));
    REQUIRE(MenuScreen::focused(ui) == "tab-game");

    // As the host asks, the window shows over the panels with the focus in
    // its box, and the footer says what to do.
    join(true);
    CHECK(MenuScreen::focused(ui) == "lobby-password");
    CHECK(ui.text_field_focused());
    for (const std::string_view id : {"lobby-password-time", "lobby-password-cancel", "lobby-password-join",
                                      "lobby-password-help", "lobby-password-hint"}) {
        CAPTURE(id);
        CHECK(shows(ui, id));
    }
    CHECK_FALSE(shows(ui, "lobby-help"));

    // Each second it counts down to 1, it ticks, as WA.exe's join dialog
    // does: not as it opens, nor within a second, nor at 0, nor stopped.
    CHECK(screen.take_sounds().empty());
    join(true, 29500);
    CHECK(screen.take_sounds().empty());
    join(true, 29000);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::HOVER});
    join(true, 1000);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::HOVER});
    join(true, 0);
    join(true, std::nullopt);
    join(true, 500);
    CHECK(screen.take_sounds().empty());

    // What is typed goes with the box's action, and Enter gives it.
    CHECK(ui.apply(TextTyped{.text = "pw"}));
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:password:pw"});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:join:pw"});

    // The arrows go between the box, JOIN and CANCEL, and no further.
    CHECK(pressed(ui, Key::DOWN) == "lobby-password-join");
    CHECK(pressed(ui, Key::RIGHT) == "lobby-password-join");
    CHECK(pressed(ui, Key::DOWN) == "lobby-password-join");
    CHECK(pressed(ui, Key::LEFT) == "lobby-password-cancel");
    CHECK(pressed(ui, Key::LEFT) == "lobby-password-cancel");
    CHECK(pressed(ui, Key::DOWN) == "lobby-password-cancel");
    CHECK(pressed(ui, Key::RIGHT) == "lobby-password-join");
    CHECK(pressed(ui, Key::UP) == "lobby-password");
    CHECK(pressed(ui, Key::UP) == "lobby-password");
    std::ignore = ui.take_actions();
    CHECK(pressed(ui, Key::DOWN) == "lobby-password-join");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:join"});

    // Once the window closes, the focus goes back to the tab.
    join(false);
    CHECK_FALSE(shows(ui, "lobby-password"));
    CHECK(MenuScreen::focused(ui) == "tab-game");
    CHECK(screen.page() == MenuPage::LOBBY);

    // Asked while the player is on another tab, the box takes the focus as
    // the player comes back to the lobby.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::REPLAYS);
    join(true);
    CHECK(MenuScreen::focused(ui) != "lobby-password");
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::LOBBY);
    join(true);
    CHECK(MenuScreen::focused(ui) == "lobby-password");

    // CANCEL leaves the game, as back does.
    join(true);
    CHECK(pressed(ui, Key::DOWN) == "lobby-password-join");
    CHECK(pressed(ui, Key::LEFT) == "lobby-password-cancel");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    const std::vector<std::string> actions = ui.take_actions();
    REQUIRE(actions == std::vector<std::string>{std::string(wh::app::CANCEL_JOIN_ACTION)});
    CHECK(screen.apply_action(actions.front(), ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::JOIN_GAME);
    // Elsewhere it does nothing.
    CHECK(screen.apply_action(wh::app::CANCEL_JOIN_ACTION, ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::JOIN_GAME);

    // The window gone with its lobby, a lobby opened again keeps its own
    // focus.
    screen.follow_password_window({}, ui);
    CHECK(screen.apply_action("host:lobby", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::LOBBY);
    REQUIRE(MenuScreen::focus(ui, "tab-replays"));
    screen.follow_password_window({}, ui);
    CHECK(MenuScreen::focused(ui) == "tab-replays");
    CHECK(logs.warnings().empty());
}

TEST_CASE("a failed host attempt on another tab preserves Settings focus until the player returns to Game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_host_game_model(ui));
    const auto choose = [&](std::string_view action) {
        REQUIRE(screen.apply_action(action, ui) != ScreenRequest::QUIT);
        ui.update({.width = WIDE, .height = TALL});
    };

    choose("game:join");
    choose("join:host");
    constexpr std::string_view GAME_NAME = "Ola's game";
    wh::app::HostGameShown host{
        .room = "#AnythingGoes",
        .name = GAME_NAME,
        .password = "",
        .wormnat2 = true,
        .port = 17011,
        .opening = wh::app::HostOpening{.name = GAME_NAME, .status = wh::wormnet::HostedStatus::LISTING}};
    wh::app::show_host_game(ui, host);
    screen.follow_opening_window(true, ui);
    REQUIRE(MenuScreen::focused(ui) == "host-opening-cancel");

    choose("tab:settings");
    choose("section:sound");
    REQUIRE(MenuScreen::focus(ui, "ui-music"));
    choose("tab:replays");
    host.opening.reset();
    wh::app::show_host_game(ui, host);
    screen.follow_opening_window(false, ui);

    choose("tab:settings");
    REQUIRE(screen.page() == MenuPage::SETTINGS_SOUND);
    CHECK(MenuScreen::focused(ui) == "ui-music");
    choose("tab:game");
    screen.follow_opening_window(false, ui);
    REQUIRE(screen.page() == MenuPage::HOST_GAME);
    CHECK(MenuScreen::focused(ui) == "host-open");
}

TEST_CASE("while a hosted game opens, Host a game shows its opening window on CANCEL until open or cancelled",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_host_game_model(ui));
    must(wh::app::add_lobby_model(ui));
    ui.update({.width = WIDE, .height = TALL});
    for (const std::string_view action : {"game:join", "join:host"}) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }
    REQUIRE(screen.page() == MenuPage::HOST_GAME);

    std::string opening_name = "Ola's game";
    const auto show_opening = [&](wh::wormnet::HostedStatus status) {
        wh::app::show_host_game(ui, {.room = "#AnythingGoes",
                                     .name = opening_name,
                                     .password = "",
                                     .wormnat2 = true,
                                     .port = 17011,
                                     .opening = wh::app::HostOpening{.name = opening_name, .status = status}});
        screen.follow_opening_window(wh::wormnet::is_opening(status), ui);
        ui.update({.width = WIDE, .height = TALL});
    };

    show_opening(wh::wormnet::HostedStatus::REACHING_PROXY);
    CHECK(shows(ui, "host-opening-window"));
    CHECK(shown_words(ui, "menu", "host-opening-title") == "Opening Ola's game");
    CHECK(shown_words(ui, "menu", "host-opening-status") == "Reaching the WormNAT2 proxy…");
    CHECK(shows(ui, "host-opening-cancel"));
    CHECK(shows(ui, "host-opening-help"));
    CHECK(shows(ui, "host-opening-hint"));
    CHECK(shows(ui, "host-opening-back"));
    CHECK(MenuScreen::focused(ui) == "host-opening-cancel");

    for (const Key arrow : {Key::UP, Key::DOWN, Key::LEFT, Key::RIGHT}) {
        CHECK(pressed(ui, arrow) == "host-opening-cancel");
    }

    // Tab and Down from the tab bar cannot focus controls behind the veil.
    std::ignore = ui.take_actions();
    const std::string tabbed = pressed(ui, Key::TAB);
    CHECK(tabbed != "host-name");
    CHECK(tabbed != "host-password");
    CHECK(tabbed != "host-wormnat2");
    CHECK(tabbed != "host-open");
    CHECK(pressed(ui, Key::DOWN) == "host-opening-cancel");
    CHECK(ui.take_actions().empty());

    // Switching tabs while listing does not touch stale controls on return,
    // and brings focus back to CANCEL.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::REPLAYS);
    show_opening(wh::wormnet::HostedStatus::LISTING);
    CHECK_FALSE(shows(ui, "host-opening-status"));
    CHECK(MenuScreen::focused(ui) != "host-opening-cancel");
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::HOST_GAME);
    show_opening(wh::wormnet::HostedStatus::LISTING);
    CHECK(shows(ui, "host-opening-window"));
    CHECK(shown_words(ui, "menu", "host-opening-status") == "Listing the game in #AnythingGoes…");
    CHECK(MenuScreen::focused(ui) == "host-opening-cancel");

    // Esc while opening cancels without leaving Host a game, and closing the
    // window focuses HOST GAME.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.take_opening_cancelled());
    CHECK_FALSE(screen.take_opening_cancelled());
    CHECK(screen.page() == MenuPage::HOST_GAME);
    show_opening(wh::wormnet::HostedStatus::CLOSED);
    CHECK_FALSE(shows(ui, "host-opening-window"));
    CHECK_FALSE(shows(ui, "host-opening-hint"));
    CHECK(MenuScreen::focused(ui) == "host-open");

    // Clicking CANCEL emits host:cancel, and re-opening still lands on CANCEL.
    show_opening(wh::wormnet::HostedStatus::LISTING);
    REQUIRE(MenuScreen::focused(ui) == "host-opening-cancel");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    const std::vector<std::string> actions = ui.take_actions();
    REQUIRE(actions == std::vector<std::string>{std::string(wh::app::CANCEL_OPEN_ACTION)});
    show_opening(wh::wormnet::HostedStatus::CLOSED);
    CHECK(MenuScreen::focused(ui) == "host-open");
    show_opening(wh::wormnet::HostedStatus::REACHING_PROXY);
    CHECK(MenuScreen::focused(ui) == "host-opening-cancel");

    // Opening while on another tab advances the Game tab cleanly to the lobby.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::REPLAYS);
    show_opening(wh::wormnet::HostedStatus::OPEN);
    screen.open_hosted_lobby(ui);
    CHECK(screen.page() == MenuPage::REPLAYS);
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::LOBBY);
    CHECK(screen.apply_action("lobby:leave", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    REQUIRE(screen.page() == MenuPage::JOIN_GAME);
    CHECK(screen.apply_action("join:host", ui) == ScreenRequest::NONE);
    REQUIRE(screen.page() == MenuPage::HOST_GAME);

    // On a 640x480 window with a 29-character unbroken name, the opening
    // card keeps its size, its title stays one line within that width
    // without spilling glyphs past its box, and CANCEL stays inside the
    // card. (RmlUi's test interface does not expose the text shortened
    // with an ellipsis.)
    constexpr int SMALL_WIDE = 640;
    constexpr int SMALL_TALL = 480;
    wh::app::show_host_game(ui, {.room = "#AnythingGoes",
                                 .name = opening_name,
                                 .password = "",
                                 .wormnat2 = true,
                                 .port = 17011,
                                 .opening = wh::app::HostOpening{.name = opening_name,
                                                                 .status = wh::wormnet::HostedStatus::REACHING_PROXY}});
    screen.follow_opening_window(true, ui);
    ui.update({.width = SMALL_WIDE, .height = SMALL_TALL});
    const wh::rmlui::PageBox short_card = ui.box("menu", "host-opening-card").value();
    const wh::rmlui::PageBox short_title = ui.box("menu", "host-opening-title").value();
    const wh::testing::Picture short_drawn = wh::testing::draw_offscreen(
        window.device, window.window, SMALL_WIDE, SMALL_TALL, {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
        [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
            ui.draw(buffer, frame);
        });

    opening_name = "WWWWWWWWWWWWWWWWWWWWWWWWWWWWW";
    wh::app::show_host_game(ui, {.room = "#AnythingGoes",
                                 .name = opening_name,
                                 .password = "",
                                 .wormnat2 = true,
                                 .port = 17011,
                                 .opening = wh::app::HostOpening{.name = opening_name,
                                                                 .status = wh::wormnet::HostedStatus::REACHING_PROXY}});
    screen.follow_opening_window(true, ui);
    ui.update({.width = SMALL_WIDE, .height = SMALL_TALL});
    const wh::rmlui::PageBox long_card = ui.box("menu", "host-opening-card").value();
    const wh::rmlui::PageBox long_title = ui.box("menu", "host-opening-title").value();
    const wh::rmlui::PageBox long_cancel = ui.box("menu", "host-opening-cancel").value();
    const wh::testing::Picture long_drawn = wh::testing::draw_offscreen(
        window.device, window.window, SMALL_WIDE, SMALL_TALL, {.r = 0.0F, .g = 0.0F, .b = 0.0F, .a = 0.0F},
        [&ui](const wh::sdl::CommandBuffer& buffer, const wh::sdl::SwapchainTexture& frame) {
            ui.draw(buffer, frame);
        });

    CHECK(long_card.left >= 0);
    CHECK(long_card.left + long_card.width <= SMALL_WIDE);
    CHECK(long_card.width == short_card.width);
    CHECK(long_title.width == short_title.width);
    CHECK(long_title.height == short_title.height);
    CHECK(long_title.left + long_title.width <= long_card.left + long_card.width);
    CHECK(long_cancel.left >= long_card.left);
    CHECK(long_cancel.left + long_cancel.width <= long_card.left + long_card.width);

    REQUIRE(long_title.top >= 0);
    REQUIRE(long_title.top + long_title.height <= SMALL_TALL);
    REQUIRE(long_title.left + long_title.width >= 0);
    REQUIRE(long_title.left + long_title.width < SMALL_WIDE);
    bool clipped = true;
    for (int y = long_title.top; y < long_title.top + long_title.height; ++y) {
        for (int x = long_title.left + long_title.width; x < SMALL_WIDE; ++x) {
            if (long_drawn.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y)) !=
                short_drawn.at(static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y))) {
                clipped = false;
            }
        }
    }
    CHECK(clipped);

    CHECK(logs.warnings().empty());
}

TEST_CASE("Esc in the lobby's password box leaves the game", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_lobby_model(ui));
    ui.update({.width = WIDE, .height = TALL});
    for (const std::string_view action : {"game:join", "host:lobby"}) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui,
                        {.name = "Elite only",
                         .room = std::nullopt,
                         .host = "Nemo",
                         .players = {},
                         .teams = {},
                         .can_add = false,
                         .chat = {},
                         .scheme = {},
                         .map = "",
                         .side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::JOINING,
                                                    .end = wh::protocol::lobby::End::NONE,
                                                    .nick = "Ewa",
                                                    .typed = {},
                                                    .ready_takes = false,
                                                    .start_pending = false,
                                                    .password_asked = true,
                                                    .password = {},
                                                    .password_left_ms = std::nullopt,
                                                    .password_sent = false,
                                                    .country = {}}},
                        values);
    screen.follow_password_window({.shown = true, .left_ms = std::nullopt}, ui);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "lobby-password");
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = false}, ui));
    CHECK(screen.page() == MenuPage::JOIN_GAME);
}

TEST_CASE(
    "the lobby of a game joined shows the host's game, the player's ready switch and Say, and lets it bring and "
    "take back its own teams",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    must(wh::app::add_lobby_model(ui));
    ui.update({.width = WIDE, .height = TALL});
    for (const std::string_view action : {"game:join", "host:lobby"}) {
        CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    }
    REQUIRE(screen.page() == MenuPage::LOBBY);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false},
                                                        {.nick = "Ewa", .host = false, .ready = false}};
    const std::vector<wh::wormnet::LobbyTeamRow> teams{
        {.name = "Robaki", .owner = "Ola", .colour = 0, .worms = 4, .handicap = 0, .slot = 0},
        {.name = "Krety", .owner = "Ewa", .colour = 1, .worms = 4, .handicap = 0, .slot = 1}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui,
                        {.name = "Ola's game",
                         .room = "#AnythingGoes",
                         .host = "Ola",
                         .players = players,
                         .teams = teams,
                         .can_add = true,
                         .chat = {},
                         .scheme = {},
                         .map = "Junk",
                         .side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::LOBBY,
                                                    .end = wh::protocol::lobby::End::NONE,
                                                    .nick = "Ewa",
                                                    .typed = {},
                                                    .ready_takes = true,
                                                    .start_pending = false,
                                                    .password_asked = false,
                                                    .password = {},
                                                    .password_left_ms = std::nullopt,
                                                    .password_sent = false,
                                                    .country = {}}},
                        values);
    ui.update({.width = WIDE, .height = TALL});

    // START, its line and its hint are the host's; the player has its ready
    // switch and Say, with X and Y.
    for (const std::string_view id : {"lobby-start-line", "lobby-start", "lobby-start-hint"}) {
        CAPTURE(id);
        CHECK_FALSE(shows(ui, id));
    }
    for (const std::string_view id : {"lobby-ready", "lobby-say", "lobby-ready-hint", "lobby-chat-hint"}) {
        CAPTURE(id);
        CHECK(shows(ui, id));
    }

    // Down goes through the players to the ready switch, whose press turns
    // it over, and the footer tells what it does for a player.
    REQUIRE(MenuScreen::focused(ui) == "tab-game");
    CHECK(pressed(ui, Key::DOWN) == "player-0");
    CHECK(pressed(ui, Key::DOWN) == "player-1");
    CHECK(pressed(ui, Key::DOWN) == "lobby-ready");
    CHECK(shows(ui, "lobby-joined-ready-help"));
    CHECK_FALSE(shows(ui, "lobby-ready-help"));
    std::ignore = ui.take_actions();
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{std::string(wh::app::READY_ACTION)});
    CHECK(pressed(ui, Key::UP) == "player-1");

    // Y goes to Say, whose footer tells of /afk too.
    CHECK(screen.apply_action("lobby:chat", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "lobby-say");
    CHECK(shows(ui, "lobby-joined-say-help"));
    CHECK_FALSE(shows(ui, "lobby-say-help"));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = false}, ui));
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "player-1");

    // The player's own team, beside its row: a press takes it back, and the
    // footer says so.
    CHECK(pressed(ui, Key::RIGHT) == "team-1");
    CHECK(shows(ui, "lobby-own-team-help"));
    CHECK(shows(ui, "lobby-own-team-hint"));
    CHECK_FALSE(shows(ui, "lobby-joined-team-help"));
    std::ignore = ui.take_actions();
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"lobby:take-back:1"});

    // The host's team only shows: a press asks for nothing, and the footer
    // says what it is.
    CHECK(pressed(ui, Key::UP) == "team-0");
    CHECK(shows(ui, "lobby-joined-team-help"));
    CHECK_FALSE(shows(ui, "lobby-own-team-hint"));
    std::ignore = ui.take_sounds();
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(ui.take_actions().empty());
    CHECK_FALSE(shows(ui, "lobby-team-colour"));
    CHECK(pressed(ui, Key::DOWN) == "team-1");

    // Add your team opens the player's saved teams.
    CHECK(pressed(ui, Key::DOWN) == "team-2");
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = true});
    std::ignore = ui.apply(KeyChanged{.key = Key::RETURN, .down = false});
    CHECK(ui.take_actions() == std::vector<std::string>{"match:add-team"});

    // The host started while the player isn't ready: the line under the
    // switch says it waits.
    wh::app::show_lobby(ui,
                        {.name = "Ola's game",
                         .room = "#AnythingGoes",
                         .host = "Ola",
                         .players = players,
                         .teams = teams,
                         .can_add = true,
                         .chat = {},
                         .scheme = {},
                         .map = "Junk",
                         .side = wh::app::LobbyJoin{.step = wh::protocol::lobby::Step::LOBBY,
                                                    .end = wh::protocol::lobby::End::NONE,
                                                    .nick = "Ewa",
                                                    .typed = {},
                                                    .ready_takes = true,
                                                    .start_pending = true,
                                                    .password_asked = false,
                                                    .password = {},
                                                    .password_left_ms = std::nullopt,
                                                    .password_sent = false,
                                                    .country = {}}},
                        values);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "lobby-start-line"));
    CHECK_FALSE(shows(ui, "lobby-start"));

    // The game joined ended by itself: the page goes back to the WormNET
    // page, which a second word leaves as it is.
    screen.game_ended(ui);
    CHECK(screen.page() == MenuPage::JOIN_GAME);
    screen.game_ended(ui);
    CHECK(screen.page() == MenuPage::JOIN_GAME);
    CHECK(logs.warnings().empty());
}

namespace {

// Match setup on a window of the usual size, its scheme stepped down to the
// player's file "Mine".
void on_own_scheme(MenuScreen& screen, UI& ui) {
    const std::vector<wh::game::UserScheme> files{
        {.file = "Mine",
         .scheme = wh::game::MatchScheme::from_file("Mine", wh::assets::test::made_builtin_schemes().load(3).bytes)},
    };
    for (int step = 0; step < 2; ++step) {
        CHECK(screen.apply_action("scheme:pick:down", ui) == ScreenRequest::STEP_SCHEME);
        CHECK(screen.step_scheme(wh::assets::test::made_builtin_schemes(), files, ui).empty());
    }

    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(screen.choices().scheme.file() == "Mine");
}

}  // namespace

TEST_CASE("Match setup's SAVE AS opens the scheme's window, and SAVE asks the app to save the scheme as the name typed",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "save-scheme"));
    CHECK_FALSE(shows(ui, "scheme-name"));
    CHECK(MenuScreen::focus(ui, "save-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "save-scheme-help"));
    CHECK(shows(ui, "save-scheme-hint"));
    const auto intermediate = drawn_box(window, ui, "scheme");

    // A built-in's window opens with no name, the focus in its box, and the
    // footer about the box alone.
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    REQUIRE(scheme_window_shown(ui) == WindowShown::SAVE);
    CHECK(MenuScreen::focused(ui) == "scheme-name");
    CHECK(ui.text_field_focused());
    for (const std::string_view id :
         {"save-cancel", "save-confirm", "save-note", "save-window-help", "save-window-hint", "scheme-window-back"}) {
        CAPTURE(id);
        CHECK(shows(ui, id));
    }
    for (const std::string_view id : {"save-scheme-help", "save-scheme-hint", "delete-confirm"}) {
        CAPTURE(id);
        CHECK_FALSE(shows(ui, id));
    }

    // While it shows, the page's own controls ask nothing.
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:pick:up", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().scheme.name() == "Intermediate");

    // A name that can't be a scheme's, the empty one the window opens on
    // first, is refused, with a sound and a line that says why; another name
    // takes the line back.
    const auto note = drawn_box(window, ui, "save-note");
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_action("scheme:save", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK_FALSE(screen.scheme_save().has_value());
    const auto empty = drawn_box(window, ui, "save-note");
    CHECK((empty != note));
    CHECK(screen.apply_action("scheme:save:CON", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    const auto device = drawn_box(window, ui, "save-note");
    CHECK((device != empty));
    CHECK((device != note));
    CHECK(screen.apply_action("scheme:name:My rules", ui) == ScreenRequest::NONE);
    CHECK((drawn_box(window, ui, "save-note") == note));
    CHECK(screen.apply_action("scheme:save", ui) == ScreenRequest::SAVE_SCHEME);
    CHECK(screen.scheme_save() == SchemeSave{.name = "My rules", .over = false});

    // SAVE asks for the name as WA's Save takes it: no spaces round it, nor
    // a last ".wsc".
    CHECK(screen.apply_action("scheme:save: My rules.wsc ", ui) == ScreenRequest::SAVE_SCHEME);
    CHECK(screen.scheme_save() == SchemeSave{.name = "My rules", .over = false});

    // A name saved already asks first, until another name is typed.
    screen.ask_save_over(ui);
    CHECK_FALSE(screen.scheme_save().has_value());
    CHECK((drawn_box(window, ui, "save-note") != note));
    CHECK(screen.apply_action("scheme:name:Other", ui) == ScreenRequest::NONE);
    CHECK((drawn_box(window, ui, "save-note") == note));
    CHECK(screen.apply_action("scheme:save:My rules", ui) == ScreenRequest::SAVE_SCHEME);
    screen.ask_save_over(ui);
    CHECK(screen.apply_action("scheme:save", ui) == ScreenRequest::SAVE_SCHEME);
    CHECK(screen.scheme_save() == SchemeSave{.name = "My rules", .over = true});

    // While the window saves, its DELETE isn't there to ask for.
    CHECK(screen.apply_action("scheme:delete-file", ui) == ScreenRequest::NONE);
    CHECK(screen.scheme_save() == SchemeSave{.name = "My rules", .over = true});

    // Saved, the window closes, the scheme is the file's, and the page shows
    // it so: the box names the file, and DELETE is on.
    screen.scheme_saved(ui);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK_FALSE(screen.scheme_save().has_value());
    CHECK(MenuScreen::focused(ui) == "save-scheme");
    CHECK(screen.choices().scheme.name() == "My rules");
    CHECK(screen.choices().scheme.file() == "My rules");
    CHECK((drawn_box(window, ui, "scheme") != intermediate));
    CHECK(MenuScreen::focus(ui, "delete-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "delete-scheme-help"));
    CHECK_FALSE(shows(ui, "delete-off-help"));
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::DELETE);

    // The file's window opens on its name; nothing saves before SAVE.
    CHECK(screen.apply_action("scheme:cancel", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    screen.scheme_saved(ui);
    CHECK(scheme_window_shown(ui) == WindowShown::SAVE);
    CHECK(screen.apply_action("scheme:save", ui) == ScreenRequest::SAVE_SCHEME);
    CHECK(screen.scheme_save() == SchemeSave{.name = "My rules", .over = false});
    CHECK(logs.warnings().empty());
}

TEST_CASE("Match setup's DELETE opens only for the player's file, and its window asks the app to delete it", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    // A built-in can't be deleted.
    CHECK(MenuScreen::focus(ui, "delete-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "delete-off-help"));
    CHECK_FALSE(shows(ui, "delete-scheme-hint"));
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK(screen.apply_action("scheme:delete-file", ui) == ScreenRequest::NONE);

    // The player's file can, after a question that opens on CANCEL.
    on_own_scheme(screen, ui);
    const auto mine = drawn_box(window, ui, "scheme");
    CHECK(MenuScreen::focus(ui, "delete-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "delete-scheme-help"));
    CHECK(shows(ui, "delete-scheme-hint"));
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    REQUIRE(scheme_window_shown(ui) == WindowShown::DELETE);
    CHECK(MenuScreen::focused(ui) == "delete-cancel");
    CHECK(shows(ui, "cancel-window-help"));
    CHECK_FALSE(shows(ui, "scheme-name"));
    // SAVE and a name ask nothing of it.
    CHECK(screen.apply_action("scheme:save:Other", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:name:Other", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.scheme_save().has_value());
    CHECK(scheme_window_shown(ui) == WindowShown::DELETE);

    // The arrows go between CANCEL and DELETE, and no further.
    CHECK(pressed(ui, Key::UP) == "delete-cancel");
    CHECK(pressed(ui, Key::LEFT) == "delete-cancel");
    CHECK(pressed(ui, Key::RIGHT) == "delete-confirm");
    CHECK(shows(ui, "delete-window-help"));
    CHECK(pressed(ui, Key::RIGHT) == "delete-confirm");
    CHECK(pressed(ui, Key::DOWN) == "delete-confirm");
    CHECK(pressed(ui, Key::LEFT) == "delete-cancel");

    // Not deleted, the window closes on DELETE and the scheme stays the
    // file's.
    CHECK(screen.apply_action("scheme:delete-file", ui) == ScreenRequest::DELETE_SCHEME);
    screen.scheme_deleted(false, ui);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK(MenuScreen::focused(ui) == "delete-scheme");
    CHECK(screen.choices().scheme.file() == "Mine");
    CHECK((drawn_box(window, ui, "scheme") == mine));

    // Deleted, the scheme stays as it is, the file of no name, as WA's box
    // says, and DELETE is off: the page shows it so.
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:delete-file", ui) == ScreenRequest::DELETE_SCHEME);
    screen.scheme_deleted(true, ui);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK(MenuScreen::focused(ui) == "save-scheme");
    CHECK_FALSE(screen.choices().scheme.file().has_value());
    CHECK(screen.choices().scheme.name() == "[ User defined ]");
    CHECK(screen.choices().scheme.quick_option(wh::match_setup::QuickOption::TURN_TIME) ==
          wh::assets::test::MADE_TURN_TIME);
    CHECK((drawn_box(window, ui, "scheme") != mine));
    CHECK(MenuScreen::focus(ui, "delete-scheme"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "delete-off-help"));
    CHECK_FALSE(shows(ui, "delete-scheme-help"));
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK(logs.warnings().empty());
}

TEST_CASE("back closes Match setup's scheme window as CANCEL does, and the window keeps the arrows", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    const Event back = GENERATE(Event{KeyChanged{.key = Key::ESCAPE, .down = true}},
                                Event{ActionChanged{.action = UIAction::BACK, .down = true}});

    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    // Other keys go to the window's controls, not to the page.
    CHECK_FALSE(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.page() == MenuPage::MATCH_SETUP);

    // The arrows go between the box, CANCEL and SAVE, and no further.
    CHECK(pressed(ui, Key::UP) == "scheme-name");
    CHECK(pressed(ui, Key::DOWN) == "save-confirm");
    CHECK(pressed(ui, Key::DOWN) == "save-confirm");
    CHECK(pressed(ui, Key::RIGHT) == "save-confirm");
    CHECK(pressed(ui, Key::LEFT) == "save-cancel");
    CHECK(shows(ui, "cancel-window-help"));
    CHECK(pressed(ui, Key::LEFT) == "save-cancel");
    CHECK(pressed(ui, Key::DOWN) == "save-cancel");
    CHECK(pressed(ui, Key::UP) == "scheme-name");

    // Back closes it, the page stays, and the focus goes back to SAVE AS.
    CHECK(screen.apply_input(back, ui));
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(MenuScreen::focused(ui) == "save-scheme");

    // So does CANCEL.
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::SAVE);
    CHECK(screen.apply_action("scheme:cancel", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);

    // Elsewhere the window's actions ask nothing.
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
}

TEST_CASE("a scheme stepped, saved and stepped again keeps its saved name, as WA's box does, with DELETE off",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("scheme:turn-time:up", ui) == ScreenRequest::NONE);
    CHECK(screen.choices().scheme.name() == "Intermediate *");
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("scheme:save:Mine", ui) == ScreenRequest::SAVE_SCHEME);
    screen.scheme_saved(ui);
    CHECK(screen.choices().scheme.name() == "Mine");

    CHECK(screen.apply_action("scheme:wins:up", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.choices().scheme.name() == "Mine");
    CHECK_FALSE(screen.choices().scheme.file().has_value());
    CHECK(screen.apply_action("scheme:delete", ui) == ScreenRequest::NONE);
    CHECK(scheme_window_shown(ui) == WindowShown::NONE);
    // SAVE AS opens on the name the box shows, to save over it.
    CHECK(screen.apply_action("scheme:save-as", ui) == ScreenRequest::NONE);
    REQUIRE(scheme_window_shown(ui) == WindowShown::SAVE);
    CHECK(screen.apply_action("scheme:save", ui) == ScreenRequest::SAVE_SCHEME);
    CHECK(screen.scheme_save() == SchemeSave{.name = "Mine", .over = false});
}

TEST_CASE(
    "the host's Map row opens the Map library over the lobby, whose map chosen goes to the game, and back "
    "goes to the lobby",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::optional<wh::game::MatchMapSource> match_map = screen.choices().map;
    const std::vector<std::string_view> maps = wh::game::library_maps();
    const auto tech = static_cast<std::size_t>(std::ranges::find(maps, std::string_view("Tech")) - maps.begin());
    REQUIRE(tech < maps.size());
    const auto beach = static_cast<std::size_t>(std::ranges::find(maps, std::string_view("Beach")) - maps.begin());
    REQUIRE(beach < maps.size());
    constexpr std::uint32_t SEED = 0xC0FFEE;
    constexpr std::uint32_t OTHER_SEED = 0xBADF00D;
    constexpr std::uint32_t THIRD_SEED = 0x5EED;

    // It opens on the lobby's map.
    screen.follow_lobby_map(LobbyMap{.name = "Beach", .seed = THIRD_SEED, .own = std::nullopt});
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::MAP_LIBRARY);
    CHECK(screen.holds_lobby());
    CHECK(MenuScreen::focused(ui) == wh::app::library_row_id(beach));
    screen.light_library_map(tech, SEED);
    CHECK(screen.library_lit() == wh::game::LibraryMap{.name = "Tech", .seed = SEED});

    // Chosen, it goes to the game as its card showed it, the match's map
    // stays, and the lobby's Map row is lit.
    CHECK(screen.apply_action(std::format("library:{}", tech), ui) == ScreenRequest::PICK_LIBRARY_MAP);
    CHECK(screen.choose_library_map(OTHER_SEED, ui) == wh::game::LibraryMap{.name = "Tech", .seed = SEED});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.choices().map == match_map);
    CHECK(MenuScreen::focused(ui) == "match-map");
    // With no row asking, nothing is chosen.
    CHECK_FALSE(screen.choose_library_map(OTHER_SEED, ui).has_value());

    // Opened again, the lobby's map keeps the seed picked for it.
    screen.follow_lobby_map(LobbyMap{.name = "Tech", .seed = SEED, .own = std::nullopt});
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    screen.light_library_map(tech, OTHER_SEED);
    CHECK(screen.library_lit() == wh::game::LibraryMap{.name = "Tech", .seed = SEED});
    // Chosen again, it is picked in full, on a new seed, as WA.exe's host
    // list picks the entry it shows already.
    CHECK(screen.apply_action(std::format("library:{}", tech), ui) == ScreenRequest::PICK_LIBRARY_MAP);
    CHECK(screen.choose_library_map(THIRD_SEED, ui) == wh::game::LibraryMap{.name = "Tech", .seed = THIRD_SEED});
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);

    // Back leaves it as it was.
    CHECK(screen.apply_action("match:map-library", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(MenuScreen::focused(ui) == "match-map");
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("A on another player's row in the host's lobby asks before sending the player away", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false},
                                                        {.nick = "Ewa", .host = false, .ready = false}};
    wh::rmlui::PageValues values;
    wh::app::show_lobby(ui,
                        {.name = "Ola's game",
                         .room = "#AnythingGoes",
                         .host = "Ola",
                         .players = players,
                         .teams = {},
                         .can_add = false,
                         .chat = {},
                         .scheme = {},
                         .map = "Junk",
                         .side = wh::app::LobbyHosting{.status = wh::wormnet::HostedStatus::OPEN,
                                                       .error = wh::wormnet::HostedError::NONE,
                                                       .server_message = {},
                                                       .proxy_lost = false,
                                                       .listed_at = {},
                                                       .most_players = 7,
                                                       .open_team = std::nullopt,
                                                       .typed = {},
                                                       .start = {}}},
                        values);
    screen.follow_removable_players({"Ewa"}, ui);
    ui.update({.width = WIDE, .height = TALL});
    const auto window_shows = [&ui] { return shows(ui, "lobby-remove-title"); };
    const auto enter = [&ui, &screen] {
        CHECK(ui.apply(KeyChanged{.key = Key::RETURN, .down = true}));
        std::vector<std::string> actions = ui.take_actions();
        std::vector<ScreenRequest> asked;
        asked.reserve(actions.size());
        for (const std::string& action : actions) {
            asked.push_back(screen.apply_action(action, ui));
        }

        ui.update({.width = WIDE, .height = TALL});
        return std::pair{actions, asked};
    };

    // The host's own row asks for nothing, and refuses.
    REQUIRE(MenuScreen::focus(ui, "player-0"));
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = ui.take_sounds();
    CHECK(enter().first.empty());
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK_FALSE(window_shows());
    // Nor does a player the host may not send away.
    CHECK(screen.apply_action("lobby:ask-remove:Jan", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());

    // Another player's row says so, and opens the window on CANCEL, the
    // foot's other hints gone.
    REQUIRE(MenuScreen::focus(ui, "player-1"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(shows(ui, "lobby-guest-help"));
    CHECK(shows(ui, "lobby-remove-hint"));
    CHECK(enter().first == std::vector<std::string>{"lobby:ask-remove:Ewa"});
    CHECK(window_shows());
    CHECK(MenuScreen::focused(ui) == "lobby-remove-cancel");
    CHECK(shows(ui, "lobby-keep-help"));
    CHECK(shows(ui, "lobby-remove-back"));
    CHECK_FALSE(shows(ui, "lobby-remove-hint"));
    CHECK_FALSE(shows(ui, "lobby-chat-hint"));
    CHECK(pressed(ui, Key::RIGHT) == "lobby-remove-confirm");
    CHECK(shows(ui, "lobby-remove-help"));
    // The menu's other keys do nothing while it shows; back puts it away.
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());
    CHECK(MenuScreen::focused(ui) == "player-1");
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(screen.page() == MenuPage::LOBBY);

    // CANCEL puts it away too, and so does the player leaving.
    CHECK(enter().first == std::vector<std::string>{"lobby:ask-remove:Ewa"});
    CHECK(enter().second == std::vector<ScreenRequest>{ScreenRequest::NONE});
    CHECK_FALSE(window_shows());
    CHECK(MenuScreen::focused(ui) == "player-1");
    std::ignore = enter();
    REQUIRE(window_shows());
    screen.follow_removable_players({}, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());
    CHECK(screen.apply_action("lobby:remove-player", ui) == ScreenRequest::NONE);
    CHECK(screen.take_player_removed().empty());

    // REMOVE asks the app to send the player away, once.
    screen.follow_removable_players({"Ewa"}, ui);
    std::ignore = enter();
    REQUIRE(window_shows());
    CHECK(pressed(ui, Key::RIGHT) == "lobby-remove-confirm");
    CHECK(enter().second == std::vector<ScreenRequest>{ScreenRequest::REMOVE_PLAYER});
    CHECK_FALSE(window_shows());
    CHECK(screen.take_player_removed() == "Ewa");
    CHECK(screen.take_player_removed().empty());

    // The press names its player: those who joined around Ewa since the
    // rows were shown change nothing.
    screen.follow_removable_players({"Jan", "Ewa", "Ola"}, ui);
    REQUIRE(screen.apply_action("lobby:ask-remove:Ewa", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(window_shows());
    CHECK(pressed(ui, Key::RIGHT) == "lobby-remove-confirm");
    CHECK(enter().second == std::vector<ScreenRequest>{ScreenRequest::REMOVE_PLAYER});
    CHECK(screen.take_player_removed() == "Ewa");
    screen.follow_removable_players({"Ewa"}, ui);

    // Another tab, clicked while it shows, takes the window away.
    REQUIRE(MenuScreen::focus(ui, "player-1"));
    ui.update({.width = WIDE, .height = TALL});
    std::ignore = enter();
    REQUIRE(window_shows());
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() != MenuPage::LOBBY);
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());

    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE("the host's Map row opens the Map window, whose arrows stay in it, and back puts it away", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const auto window_shows = [&ui] { return shows(ui, "lobby-map-title"); };
    // A map made needs the window: the lobby asks for none without it.
    CHECK(screen.apply_action("map:new", ui) == ScreenRequest::NONE);

    // It opens lit on New random map, the foot's hints but back's gone.
    REQUIRE(MenuScreen::focus(ui, "match-map"));
    CHECK(screen.apply_action("lobby:map", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(window_shows());
    CHECK(MenuScreen::focused(ui) == "lobby-new-map");
    CHECK(shows(ui, "lobby-new-map-help"));
    CHECK(shows(ui, "lobby-map-cancel"));
    CHECK_FALSE(shows(ui, "lobby-chat-hint"));
    CHECK_FALSE(shows(ui, "lobby-start-hint"));
    for (const std::string_view id : {"lobby-new-map", "lobby-map-library", "lobby-map-editor"}) {
        CAPTURE(id);
        const wh::rmlui::PageBox row = ui.box("menu", id).value();
        CHECK(row.left >= 0);
        CHECK(row.top >= 0);
        CHECK(row.left + row.width <= WIDE);
        CHECK(row.top + row.height <= TALL);
    }

    // The arrows stay in the window, and the menu's other keys do nothing.
    CHECK(pressed(ui, Key::UP) == "lobby-new-map");
    CHECK(pressed(ui, Key::LEFT) == "lobby-new-map");
    CHECK(pressed(ui, Key::RIGHT) == "lobby-new-map");
    CHECK(pressed(ui, Key::DOWN) == "lobby-map-library");
    CHECK(shows(ui, "lobby-map-library-help"));
    CHECK(pressed(ui, Key::DOWN) == "lobby-map-editor");
    CHECK(shows(ui, "lobby-map-editor-help"));
    CHECK(pressed(ui, Key::DOWN) == "lobby-map-editor");
    std::ignore = screen.take_sounds();
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::NEXT_TAB, .down = true}, ui));
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.take_sounds().empty());

    // Back puts it away, with a click, and the Map row is lit again.
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::BACK, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());
    CHECK(MenuScreen::focused(ui) == "match-map");
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::CLICK});
    CHECK(screen.page() == MenuPage::LOBBY);

    // New random map asks the app for a map for the game, and the window
    // goes with it.
    CHECK(screen.apply_action("lobby:map", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("map:new", ui) == ScreenRequest::NEW_MAP);
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(window_shows());
    CHECK(MenuScreen::focused(ui) == "match-map");

    // Left for another tab, it goes as well, and the Map row is lit back on
    // the lobby.
    CHECK(screen.apply_action("lobby:map", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("tab:game", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(screen.page() == MenuPage::LOBBY);
    CHECK_FALSE(window_shows());
    CHECK(MenuScreen::focused(ui) == "match-map");
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE(
    "the Map window's Map editor opens on the host's own map, and its USE THIS MAP asks the app to make it "
    "the game's",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);
    const std::optional<wh::game::MatchMapSource> match_map = screen.choices().map;
    const auto open_editor = [&] {
        CHECK(screen.apply_action("lobby:map", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
        CHECK(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
        CHECK(screen.page() == MenuPage::MAP_EDITOR);
        CHECK(screen.holds_lobby());
    };

    // On a map of the library, it opens as from Match setup with no map.
    screen.follow_lobby_map(LobbyMap{.name = "Tech", .seed = 1U, .own = std::nullopt});
    open_editor();
    CHECK(screen.map_edit().value().map() == wh::game::MapEdit(wh::game::seeded_map(0)).map());
    // Back is back on the lobby's Map row, and nothing is used.
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK_FALSE(shows(ui, "lobby-map-title"));
    CHECK(MenuScreen::focused(ui) == "match-map");
    CHECK_FALSE(screen.used_map().has_value());

    // On the host's own map, it opens on it; USE THIS MAP asks the app for
    // it, leaves the match's map as it was, and the Map row is lit.
    wh::assets::MapHeader own = wh::game::MapEdit(wh::game::seeded_map(0)).map();
    own.seed = 0x1234;
    own.objects_percent = 70;
    screen.follow_lobby_map(LobbyMap{
        .name = "", .seed = std::nullopt, .own = wh::game::MapFile{.thm = wh::assets::write_generated_thm(own)}});
    open_editor();
    CHECK(screen.map_edit().value().map() == own);
    CHECK(screen.apply_action("mapedit:objects:up", ui) == ScreenRequest::NONE);
    const wh::assets::MapHeader changed = screen.map_edit().value().map();
    CHECK(changed != own);
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::USE_LOBBY_MAP);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(screen.used_map() == wh::game::MapFile{.thm = wh::assets::write_generated_thm(changed)});
    CHECK(screen.choices().map == match_map);
    CHECK(MenuScreen::focused(ui) == "match-map");

    // A Shopper map USE THIS MAP waits for is asked of the app once it's made.
    open_editor();
    while (screen.map_edit().value().shape() < wh::game::FIRST_SHOPPER_SHAPE) {
        CHECK(screen.apply_action("mapedit:shape:up", ui) == ScreenRequest::ROLL_MAP);
        screen.roll_map(1, 2, ui);
    }

    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::NONE);
    const std::vector<std::uint8_t> land = wh::assets::ltri::encode(
        wh::assets::CLASSIC_MAP_WIDTH,
        std::vector<std::uint8_t>(std::size_t{wh::assets::CLASSIC_MAP_WIDTH} * wh::assets::CLASSIC_MAP_HEIGHT, 1));
    CHECK(screen.shopper_map_made(screen.map_edit().value().making().value(), land, ui) ==
          ScreenRequest::USE_LOBBY_MAP);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    REQUIRE(screen.used_map().has_value());
    CHECK(screen.used_map().value().shopper == wh::shopper_map_generator::ShopperStyle::CITY);
    CHECK(screen.choices().map == match_map);

    // On the host's own picture map, it opens in colour mode, and USE THIS
    // MAP asks the app for the picture as it is. A picture's sliders aren't
    // loaded, so this one has the editor's.
    wh::assets::MapHeader drawn = wh::game::MapEdit(wh::game::seeded_map(0)).map();
    drawn.seed = 0x4321;
    const wh::assets::MapPicture picture = colour_picture(drawn, 2);
    const auto picture_thm = wh::assets::write_png_thm(picture);
    REQUIRE(picture_thm);
    screen.follow_lobby_map(
        LobbyMap{.name = "", .seed = std::nullopt, .own = wh::game::MapFile{.thm = picture_thm.value()}});
    open_editor();
    CHECK(screen.map_edit().value().colour());
    CHECK(screen.apply_action("mapedit:use", ui) == ScreenRequest::USE_LOBBY_MAP);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.used_map() == wh::game::MapFile{.thm = picture_thm.value()});
    CHECK(screen.choices().map == match_map);
    for (const wh::testing::Logged& warning : logs.warnings()) {
        UNSCOPED_INFO(warning.text);
    }

    CHECK(logs.warnings().empty());
}

TEST_CASE(
    "the lobby's Weapons and All rules edit the lobby's scheme without touching Match setup's, and back returns to "
    "their buttons",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);

    // Show an open host lobby so #match-weapons and #match-rules exist on back.
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false}};
    wh::rmlui::PageValues values;
    wh::app::LobbyHosting hosting;
    hosting.status = wh::wormnet::HostedStatus::OPEN;
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = {},
                              .can_add = true,
                              .chat = {},
                              .scheme = wh::protocol::lobby::HostedScheme{},
                              .map = "Junk",
                              .side = hosting};
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});

    const wh::game::MatchScheme offline_before = screen.choices().scheme;
    wh::game::MatchScheme lobby_scheme(wh::assets::test::made_builtin_schemes());
    lobby_scheme.step_quick_option(wh::match_setup::QuickOption::TURN_TIME, wh::match_setup::StepWay::UP,
                                   wh::match_setup::StepEnds::WRAP);
    screen.follow_lobby_scheme(lobby_scheme, ui);

    // Open All rules from the lobby, edit a rule, and return to the lobby.
    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(screen.holds_lobby());
    // Over an online lobby, the WORMHEAD tab stays hidden and unreachable.
    CHECK(screen.apply_action("rules:group:wormhead", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(screen.apply_action("rules:group:wormhead", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_RULES);
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
    CHECK(screen.apply_action("wormhead:turn-mode:up", ui) == ScreenRequest::NONE);
    CHECK(screen.lobby_scheme() == lobby_scheme);
    const std::string artillery_before = shown_words(ui, "menu", "rule-artillery-mode").value();
    CHECK(screen.apply_action("rule:artillery-mode:up", ui) == ScreenRequest::CHANGE_LOBBY_SCHEME);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.lobby_scheme() != lobby_scheme);
    CHECK(shown_words(ui, "menu", "rule-artillery-mode").value() != artillery_before);
    CHECK(screen.choices().scheme == offline_before);
    // If the host refuses a change, following the host's scheme reverts the
    // open rules page too.
    screen.follow_lobby_scheme(lobby_scheme, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.lobby_scheme() == lobby_scheme);
    CHECK(shown_words(ui, "menu", "rule-artillery-mode").value() == artillery_before);
    CHECK(screen.apply_action("rule:artillery-mode:up", ui) == ScreenRequest::CHANGE_LOBBY_SCHEME);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(MenuScreen::focused(ui) == "match-rules");

    // Open Weapons from the lobby, switch team weapons, and return to the lobby.
    const wh::game::MatchScheme after_rules = screen.lobby_scheme();
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::SCHEME_WEAPONS);
    CHECK(screen.holds_lobby());
    CHECK(screen.apply_action("weapons:team", ui) == ScreenRequest::CHANGE_LOBBY_SCHEME);
    CHECK(screen.lobby_scheme() != after_rules);
    CHECK(screen.choices().scheme == offline_before);
    CHECK(screen.apply_input(KeyChanged{.key = Key::ESCAPE, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.page() == MenuPage::LOBBY);
    CHECK(MenuScreen::focused(ui) == "match-weapons");

    CHECK(logs.warnings().empty());
}

TEST_CASE(
    "a hosted WORMHEAD lobby shows the WORMHEAD tab, sends CHANGE_LOBBY_SCHEME on Turn mode edits, and hides it "
    "again for WA compatibility",
    "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const CapturedLogs logs;
    MenuScreen screen = lobby_screen(ui);

    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false}};
    wh::rmlui::PageValues values;
    wh::app::LobbyHosting hosting;
    hosting.status = wh::wormnet::HostedStatus::OPEN;
    const wh::app::LobbyShown shown{.name = "Ola's game",
                                    .room = "#AnythingGoes",
                                    .host = "Ola",
                                    .players = players,
                                    .teams = {},
                                    .can_add = true,
                                    .chat = {},
                                    .scheme = wh::protocol::lobby::HostedScheme{},
                                    .map = "Junk",
                                    .side = hosting};
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});

    const wh::game::MatchScheme offline_before = screen.choices().scheme;
    const wh::game::MatchScheme lobby_scheme(wh::assets::test::made_builtin_schemes());
    screen.follow_lobby_wormhead(true, ui);
    screen.follow_lobby_scheme(lobby_scheme, ui);

    CHECK(screen.apply_action("match:rules", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(screen.page() == MenuPage::SCHEME_RULES);
    REQUIRE(screen.holds_lobby());
    CHECK_THAT(shown_words(ui, "menu", "section-line").value_or(""), ContainsSubstring("WORMHEAD"));

    // Q wraps from Game to the WORMHEAD tab; stepping Turn mode asks the app
    // to broadcast the lobby scheme change without altering local Match setup.
    CHECK(screen.apply_input(KeyChanged{.key = Key::Q, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "wormhead-turn-mode");
    CHECK(screen.apply_action("wormhead:fog-radius:up", ui) == ScreenRequest::NONE);
    CHECK(screen.lobby_scheme() == lobby_scheme);
    CHECK(screen.apply_action("wormhead:turn-mode:up", ui) == ScreenRequest::CHANGE_LOBBY_SCHEME);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.lobby_scheme().wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);
    CHECK(screen.choices().scheme == offline_before);
    CHECK_THAT(shown_words(ui, "menu", "wormhead-turn-mode").value_or(""), ContainsSubstring("Simultaneous"));

    // Switching back to a WA compatibility lobby while on the WORMHEAD tab
    // falls back to Game, focuses its first rule, and hides the tab again.
    screen.follow_lobby_wormhead(false, ui);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "rule-worm-energy");
    CHECK_FALSE(shown_words(ui, "menu", "section-line").value_or("").contains("WORMHEAD"));
    CHECK(screen.apply_action("rules:group:wormhead", ui) == ScreenRequest::NONE);
    CHECK(screen.apply_action("wormhead:turn-mode:down", ui) == ScreenRequest::NONE);
    CHECK(screen.lobby_scheme().wormhead_rules().turn_mode == wh::assets::WormheadTurnMode::SIMULTANEOUS);
    CHECK(logs.warnings().empty());
}

namespace {

// After the first round of an offline match of two teams, the first team
// winning it, of the two wins the match needs; or the match over.
wh::app::MatchRounds first_round_won(bool match_over = false) {
    return {.played = {.count = 1, .match_over = match_over, .winner = 0, .needed = 2}, .wins = {1, 0}};
}

// A menu on Match setup between an offline match's rounds, on another menu's
// interface, whose models it shares.
MenuScreen between_rounds(UI& ui, const wh::app::MatchRounds& rounds) {
    MenuScreen screen = must(MenuScreen::create(ui, {.folder = must(base_folder()),
                                                     .tab = MenuTab::GAME,
                                                     .on_match_setup = true,
                                                     .choices = {},
                                                     .rounds = rounds}));
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(screen.page() == MenuPage::MATCH_SETUP);
    return screen;
}

// Match setup's `action` between an offline match's rounds: refused, and
// nothing changed.
void refused_between_rounds(std::string_view action) {
    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen first = must(menu_screen(ui, must(base_folder())));
    MenuScreen screen = between_rounds(ui, first_round_won());
    const wh::app::MatchChoices before = screen.choices();
    CAPTURE(action);
    CHECK(screen.apply_action(action, ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.choices().scheme == before.scheme);
    CHECK(screen.rounds() == first_round_won());
}

}  // namespace

// Two tests, each quick: every action builds a menu of its own.
TEST_CASE("between an offline match's rounds Match setup's scheme, map and teams are refused, and change nothing",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    refused_between_rounds(GENERATE("scheme:pick:up", "scheme:turn-time:up", "map:new", "match:add-team"));
}

TEST_CASE("between an offline match's rounds Match setup's windows are refused, and change nothing", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    refused_between_rounds(GENERATE("match:rules", "match:weapons", "match:map-editor", "match:map-library"));
}

TEST_CASE("between an offline match's rounds Match setup isn't left for another tab, but back can end the match",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen first = must(menu_screen(ui, must(base_folder())));
    MenuScreen screen = between_rounds(ui, first_round_won());
    CHECK(screen.apply_input(KeyChanged{.key = Key::PAGE_DOWN, .down = true}, ui));
    CHECK(screen.apply_input(ActionChanged{.action = UIAction::PREVIOUS_TAB, .down = true}, ui));
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED, Sound::REFUSED, Sound::REFUSED});
    CHECK(screen.page() == MenuPage::MATCH_SETUP);
    CHECK(screen.rounds().has_value());

    // End the match, and Match setup is its own again: the tabs go round.
    CHECK(screen.apply_action("match:end", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.rounds().has_value());
    CHECK(screen.apply_action("tab:replays", ui) == ScreenRequest::NONE);
    CHECK(screen.page() == MenuPage::REPLAYS);
}

TEST_CASE("once an offline match is over START on Match setup is refused, and End the match makes it the page's own",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen first = must(menu_screen(ui, must(base_folder())));
    MenuScreen screen = between_rounds(ui, first_round_won(true));
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::NONE);
    CHECK(screen.take_sounds() == std::vector<Sound>{Sound::REFUSED});
    CHECK(screen.rounds().has_value());

    CHECK(screen.apply_action("match:end", ui) == ScreenRequest::NONE);
    CHECK_FALSE(screen.rounds().has_value());
    CHECK(MenuScreen::focused(ui) == "start-match");
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::START_MATCH);
}

TEST_CASE("between an offline match's rounds START is lit, and the Map window takes no focus", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen first = must(menu_screen(ui, must(base_folder())));
    MenuScreen screen = between_rounds(ui, first_round_won());
    CHECK(MenuScreen::focused(ui) == "start-match");
    CHECK(screen.apply_action("match:start", ui) == ScreenRequest::START_MATCH);
    // Right of the Teams window, going round, is the Map's.
    CHECK(screen.apply_input(KeyChanged{.key = Key::E, .down = true}, ui));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(MenuScreen::focused(ui) == "start-match");
}

TEST_CASE("the match's teams dropped for another game folder's end an offline match between its rounds", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    const MenuScreen first = must(menu_screen(ui, must(base_folder())));
    MenuScreen screen = between_rounds(ui, first_round_won());
    screen.drop_teams();
    CHECK_FALSE(screen.rounds().has_value());
}

TEST_CASE("Match setup's footer hints follow the focused control, its stepper capability, and its active action",
          "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    const auto foot_words = [&ui] { return wh::rmlui::test::shown_words(ui, "menu", "page").value_or(""); };
    const auto focus_control = [&ui](std::string_view id) {
        REQUIRE(MenuScreen::focus(ui, id));
        ui.update({.width = WIDE, .height = TALL});
    };
    static constexpr std::string_view STEP_CAPS = "\xE2\x80\xB9 \xE2\x80\xBA";

    // #scheme is a stepper with no Enter action: shows ‹ › Change, no Enter Change.
    REQUIRE(MenuScreen::focused(ui) == "scheme");
    const std::string scheme_words = foot_words();
    CHECK(scheme_words.contains(std::format("{} Change", STEP_CAPS)));
    CHECK_FALSE(scheme_words.contains("Enter Change"));

    // #turn-time is an active stepper with an Enter action.
    focus_control("turn-time");
    const std::string turn_words = foot_words();
    CHECK(turn_words.contains(std::format("{} Change", STEP_CAPS)));
    CHECK(turn_words.contains("Enter Change"));

    // #new-map is a plain button: shows Enter New map, no stepper hint.
    focus_control("new-map");
    const std::string map_words = foot_words();
    CHECK_FALSE(map_words.contains(std::format("{} Change", STEP_CAPS)));
    CHECK(map_words.contains("Enter New map"));

    // Built-in scheme: #delete-scheme hides its action hint.
    focus_control("delete-scheme");
    CHECK_FALSE(shows(ui, "delete-scheme-hint"));
    CHECK_FALSE(foot_words().contains("Enter Delete"));

    // Switching to gamepad mode updates <hint-glyph> caps in the footer.
    wh::app::show_hints(ui, true);
    ui.update({.width = WIDE, .height = TALL});
    focus_control("new-map");
    CHECK(foot_words().contains("A New map"));
    CHECK_FALSE(foot_words().contains("Enter New map"));
}

TEST_CASE("Map editor's footer hints drop stepper and New map when a picture map disables them", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    static constexpr std::string_view STEP_CAPS = "\xE2\x80\xB9 \xE2\x80\xBA";
    const auto foot_words = [](const UI& ui) { return wh::rmlui::test::shown_words(ui, "menu", "page").value_or(""); };

    {
        UI ui = must(UI::create(window.device, window.swapchain));
        load_fonts(ui);
        MenuScreen screen = must(menu_screen(ui, must(base_folder())));
        CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});
        CHECK(screen.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
        ui.update({.width = WIDE, .height = TALL});

        // Generated mode: #map-shape has both ‹ › Change and Enter New map.
        REQUIRE(MenuScreen::focused(ui) == "map-shape");
        const std::string generated = foot_words(ui);
        CHECK(generated.contains(std::format("{} Change", STEP_CAPS)));
        CHECK(generated.contains("Enter New map"));

        // #map-theme has stepper hint without Enter hint.
        REQUIRE(MenuScreen::focus(ui, "map-theme"));
        ui.update({.width = WIDE, .height = TALL});
        const std::string theme_words = foot_words(ui);
        CHECK(theme_words.contains(std::format("{} Change", STEP_CAPS)));
        CHECK_FALSE(theme_words.contains("Enter"));
    }

    // Picture mode disables shape/bridges/objects steppers and New map.
    wh::assets::MapHeader drawn = wh::game::MapEdit(wh::game::seeded_map(0)).map();
    const wh::assets::MapPicture picture = colour_picture(drawn, 2);
    const auto picture_thm = wh::assets::write_png_thm(picture);
    REQUIRE(picture_thm);
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen lobby = lobby_screen(ui);
    lobby.follow_lobby_map(
        LobbyMap{.name = "", .seed = std::nullopt, .own = wh::game::MapFile{.thm = picture_thm.value()}});
    const std::vector<wh::wormnet::LobbyPlayer> players{{.nick = "Ola", .host = true, .ready = false}};
    wh::rmlui::PageValues values;
    wh::app::LobbyHosting hosting;
    hosting.status = wh::wormnet::HostedStatus::OPEN;
    wh::app::LobbyShown shown{.name = "Ola's game",
                              .room = "#AnythingGoes",
                              .host = "Ola",
                              .players = players,
                              .teams = {},
                              .can_add = true,
                              .chat = {},
                              .scheme = wh::protocol::lobby::HostedScheme{},
                              .map = "Junk",
                              .side = hosting};
    wh::app::show_lobby(ui, shown, values);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(lobby.apply_action("match:map-editor", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    REQUIRE(MenuScreen::focused(ui) == "map-shape");
    const std::string colour_words = foot_words(ui);
    CHECK_FALSE(colour_words.contains(std::format("{} Change", STEP_CAPS)));
    CHECK_FALSE(colour_words.contains("Enter New map"));

    // Clicking a disabled stepper arrow emits a single Sound::REFUSED and no action.
    const wh::rmlui::PageBox shape_box = ui.box("menu", "map-shape").value();
    const float arrow_x = static_cast<float>(shape_box.left) + 8.0F;
    const float arrow_y = static_cast<float>(shape_box.top) + (static_cast<float>(shape_box.height) * 0.5F);
    CHECK(ui.apply(PointerMoved{.x = arrow_x, .y = arrow_y}));
    (void)ui.take_sounds();
    (void)ui.take_actions();
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = true, .x = arrow_x, .y = arrow_y}));
    CHECK(ui.apply(PointerButtonChanged{.button = PointerButton::LEFT, .down = false, .x = arrow_x, .y = arrow_y}));
    CHECK(ui.take_actions().empty());
    CHECK(ui.take_sounds() == std::vector<Sound>{Sound::REFUSED});
}

TEST_CASE("Weapons page hides RS Value when #weapon-show has focus in gamepad mode", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("game:play", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});
    CHECK(screen.apply_action("match:weapons", ui) == ScreenRequest::NONE);
    wh::app::show_hints(ui, true);
    ui.update({.width = WIDE, .height = TALL});

    const auto foot_words = [&ui] { return wh::rmlui::test::shown_words(ui, "menu", "page").value_or(""); };
    static constexpr std::string_view STEP_CAPS = "\xE2\x80\xB9 \xE2\x80\xBA";

    // On a weapon tile, RS Value shows and ‹ › Value stays hidden.
    REQUIRE(MenuScreen::focused(ui) == "weapon-0");
    const std::string tile_words = foot_words();
    CHECK(tile_words.contains("RS Value"));
    CHECK_FALSE(tile_words.contains(std::format("{} Value", STEP_CAPS)));

    // On #weapon-show, ‹ › Value replaces RS Value even in gamepad mode.
    REQUIRE(MenuScreen::focus(ui, "weapon-show"));
    ui.update({.width = WIDE, .height = TALL});
    const std::string show_words = foot_words();
    CHECK(show_words.contains(std::format("{} Value", STEP_CAPS)));
    CHECK_FALSE(show_words.contains("RS Value"));
}

TEST_CASE("the General section's Open button asks for the releases page from keyboard and gamepad", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    const auto press_key = [&ui](Key key) {
        CHECK(ui.apply(KeyChanged{.key = key, .down = true}));
        CHECK(ui.apply(KeyChanged{.key = key, .down = false}));
    };
    const auto press_action = [&ui](UIAction action) {
        CHECK(ui.apply(ActionChanged{.action = action, .down = true}));
        CHECK(ui.apply(ActionChanged{.action = action, .down = false}));
    };

    for (int step = 0; step < 3; ++step) {
        press_key(Key::DOWN);
    }
    CHECK(MenuScreen::focused(ui) == "open-releases");
    press_key(Key::RETURN);
    CHECK(ui.take_actions() == std::vector<std::string>{"settings:releases"});

    REQUIRE(MenuScreen::focus(ui, "change-folder"));
    for (int step = 0; step < 3; ++step) {
        press_action(UIAction::DOWN);
    }
    CHECK(MenuScreen::focused(ui) == "open-releases");
    press_action(UIAction::ACCEPT);
    CHECK(ui.take_actions() == std::vector<std::string>{"settings:releases"});
}

TEST_CASE("Settings General footer action hint tracks Change, Reset, and hides on name field", "[app]") {
    if (!gpu_available()) {
        SKIP("no video driver or GPU device");
    }

    const HiddenWindow window = hidden_window();
    UI ui = must(UI::create(window.device, window.swapchain));
    load_fonts(ui);
    MenuScreen screen = must(menu_screen(ui, must(base_folder())));
    CHECK(screen.apply_action("tab:settings", ui) == ScreenRequest::NONE);
    ui.update({.width = WIDE, .height = TALL});

    const auto foot_words = [&ui] { return wh::rmlui::test::shown_words(ui, "menu", "page").value_or(""); };
    REQUIRE(MenuScreen::focused(ui) == "change-folder");
    CHECK(foot_words().contains("Enter Change"));

    REQUIRE(MenuScreen::focus(ui, "player-name"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK_FALSE(foot_words().contains("Enter"));

    REQUIRE(MenuScreen::focus(ui, "reset-settings"));
    ui.update({.width = WIDE, .height = TALL});
    CHECK(foot_words().contains("Enter Reset"));
}
