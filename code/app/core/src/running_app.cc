// SPDX-License-Identifier: GPL-3.0-or-later
#include <running_app.hh>

#include <minimized_wake.hh>
#include <online/host_place.hh>
#include <online/password_window.hh>
#include <pages/add_team_page.hh>
#include <pages/controls_page.hh>
#include <pages/hints_page.hh>
#include <pages/host_game_page.hh>
#include <pages/join_game_page.hh>
#include <pages/lobby_page.hh>
#include <pages/map_editor_page.hh>
#include <pages/map_files_window.hh>
#include <pages/map_library_page.hh>
#include <pages/match_map_page.hh>
#include <pages/match_setup_page.hh>
#include <pages/replays_page.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_weapons_page.hh>
#include <pages/sections_page.hh>
#include <pages/settings_page.hh>
#include <pages/team_editor_page.hh>
#include <pages/team_steps.hh>
#include <pages/version_line.hh>
#include <pages/welcome_page.hh>
#include <screens/loading_screen.hh>
#include <screens/match_screen.hh>
#include <screens/menu_screen.hh>
#include <screens/menu_world.hh>
#include <screens/screen.hh>
#include <screens/screen_request.hh>
#include <screens/stage_view.hh>

#include <wh/app/game_files.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/game_files/wormhead_rules.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/assets/program/program_version.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/profile/default_bindings.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/game/maps/import_pictures.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/maps/saved_maps.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/menu/menu_stage.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/game/rounds/offline_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/schemes/user_schemes.hh>
#include <wh/game/teams/new_team.hh>
#include <wh/game/teams/team_commit.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/game/teams/team_icons.hh>
#include <wh/game/teams/team_samples.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/game/teams/team_store.hh>
#include <wh/match_setup/game_schemes.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/menu/menu_page.hh>
#include <wh/protocol/session/round_exchange.hh>
#include <wh/rmlui/page_layer.hh>
#include <wh/rmlui/shown_text.hh>
#include <wh/sdl/clock.hh>
#include <wh/sdl/files/folders.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/input/text_input.hh>
#include <wh/sdl/messages.hh>
#include <wh/sdl/random.hh>
#include <wh/sdl/screens/saved_screen.hh>
#include <wh/sdl/screens/screens.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/sound.hh>
#include <wh/utils/utf8.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/listed_game.hh>

#include <spdlog/spdlog.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <format>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

namespace wh::app {

// A stick pushed half way is a direction to the interface as to the game.
static_assert(ui::UIInput::STICK_THRESHOLD == game::GameInput::STICK_THRESHOLD);

namespace {

constexpr SDL_FColor CLEAR_COLOUR = {.r = 0.05F, .g = 0.08F, .b = 0.2F, .a = 1.0F};
// Next to the executable (wh_app_files in code/app/core's CMakeLists.txt):
// the menu's text face, the one of its headings and buttons, and the one of
// its numbers and small labels.
constexpr std::array FONT_FILES = {"fonts/Nunito-Bold.ttf", "fonts/LilitaOne-Regular.ttf",
                                   "fonts/JetBrainsMono-Bold.ttf"};
// Next to the executable, as the menu's pages are.
constexpr const char* TOAST_PAGE = "pages/toast.rml";
constexpr const char* MATCH_MARK_PAGE = "pages/match-mark.rml";
constexpr const char* SIMULTANEOUS_HUD_PAGE = "pages/simultaneous-hud.rml";
constexpr const char* PLEASE_WAIT_PAGE = "pages/please-wait.rml";
constexpr const char* LOADING_SPINNER_PAGE = "pages/loading-spinner.rml";
// A match on this machine needs two teams, as the Game page says.
constexpr std::size_t MATCH_LEAST_TEAMS = 2;
// Why a match stopped where the sim did a step it doesn't do yet.
constexpr std::string_view UNPORTED_REASON = "Something happened in it that WORMHEAD doesn't play yet.";
constexpr std::string_view HOST_LOST_REASON = "The round with the host ended early. It wasn't counted.";

// `reason` as a sentence, from a capital letter.
std::string sentence(std::string_view reason) {
    std::string because(reason);
    if (!because.empty() && because.front() >= 'a' && because.front() <= 'z') {
        because.front() = static_cast<char>(because.front() - 'a' + 'A');
    }

    return because;
}

// The built-in schemes of the game in `game_folder`, or why they don't read.
// The log says which version of WA.exe they came from.
std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure> read_game_builtins(
    const std::filesystem::path& game_folder) {
    // An empty folder would read the working folder's WA.exe instead.
    const auto program =
        game_folder.empty() ? std::nullopt : filesystem::GameFolder(game_folder).read(match_setup::GAME_PROGRAM_FILE);
    if (!program) {
        return std::unexpected(assets::BuiltinSchemesFailure{.error = assets::BuiltinSchemesError::NO_PROGRAM});
    }

    const auto version = assets::program_version(*program);
    const std::string from =
        version ? std::format("WA.exe {}.{}.{}.{}", version->major, version->minor, version->build, version->revision)
                : std::string("a WA.exe whose version doesn't read");
    auto builtins = assets::BuiltinSchemes::read(*program);
    if (!builtins) {
        spdlog::warn("the built-in schemes of {} don't read: {}", from, unread_schemes_text(builtins.error()));
        return builtins;
    }

    spdlog::info("the built-in schemes are {}'s", from);
    return builtins;
}

// What the toast says of a recording that doesn't play: the row's names
// for it, and the reason as a sentence.
Toast::Words refused_words(const game::ReplayEntry& entry, std::string_view reason) {
    return {.heading = "This replay doesn't play",
            .name = entry.date.empty() ? entry.title : std::format("{} ({})", entry.title, entry.date),
            .reason = sentence(reason)};
}

// `match` shown at the window's size, as the swapchain's textures are, and
// with the player's `look`, drawn by `backend`, its view zoomed and moved
// where the player's `bindings` put that.
std::expected<MatchScreen, std::string> match_screen(game::Match&& match, const game::MatchLook& look,
                                                     const controls::BindingSet& bindings, game::DrawBackend backend,
                                                     const sdl::GpuDevice& device, const sdl::Swapchain& swapchain,
                                                     const sdl::Window& window) {
    const auto size = sdl::pixel_size(window);
    if (!size) {
        return std::unexpected(size.error());
    }

    match.set_backend(backend);
    auto screen = MatchScreen::create(std::move(match), device, sdl::swapchain_format(swapchain), *size, look);
    if (screen) {
        screen->set_bindings(bindings);
    }

    return screen;
}

// The menu's world from the game's files in `game_folder`, at the window's
// size, drawn by `backend`. None without the game's files, and none, with a
// warning, when the files are there and it doesn't load.
std::optional<MenuWorld> menu_world(const std::filesystem::path& game_folder, game::DrawBackend backend,
                                    const sdl::GpuDevice& device, const sdl::Swapchain& swapchain,
                                    const sdl::Window& window) {
    if (!has_game_files(game_folder)) {
        return std::nullopt;
    }

    const auto size = sdl::pixel_size(window);
    auto world = size ? MenuWorld::create(game_folder, device, sdl::swapchain_format(swapchain), *size, backend)
                      : std::expected<MenuWorld, std::string>(std::unexpected(size.error()));
    if (!world) {
        spdlog::warn("the menu has no sky: {}", world.error());
        return std::nullopt;
    }

    return std::move(*world);
}

// The menu's stage from the game's files in `game_folder`, drawn by
// `backend`. None without them, and none, with a warning, when they are
// there and it doesn't load.
std::optional<StageView> menu_stage(const std::filesystem::path& game_folder, game::DrawBackend backend,
                                    const sdl::GpuDevice& device, const sdl::Swapchain& swapchain) {
    if (!has_game_files(game_folder)) {
        return std::nullopt;
    }

    auto stage = game::MenuStage::load(filesystem::GameFolder(game_folder), sdl::random_bits());
    if (stage) {
        stage->set_backend(backend);
    }

    auto view = stage ? StageView::create(std::move(*stage), device, sdl::swapchain_format(swapchain))
                      : std::expected<StageView, std::string>(std::unexpected(stage.error()));
    if (!view) {
        spdlog::warn("the menu has no stage: {}", view.error());
        return std::nullopt;
    }

    return std::move(*view);
}

// The pages are the menu's: a match's screen, with the player's `look` and
// `bindings`, shows none. A match that can't be shown leaves the app on the
// menu, over the world of the game's files in `game_folder`. Either is drawn
// by `backend`.
std::expected<Screen, std::string> first_screen(rmlui::UI& ui, const std::filesystem::path& folder,
                                                const std::filesystem::path& game_folder,
                                                std::optional<game::Match>&& match, const game::MatchLook& look,
                                                const controls::BindingSet& bindings, game::DrawBackend backend,
                                                bool welcome, const sdl::GpuDevice& device,
                                                const sdl::Swapchain& swapchain, const sdl::Window& window) {
    if (match) {
        auto shown = match_screen(*std::move(match), look, bindings, backend, device, swapchain, window);
        if (shown) {
            return Screen(std::move(*shown));
        }

        spdlog::warn("the match isn't shown, so the app starts on the menu: {}", shown.error());
    }

    auto menu = welcome ? MenuScreen::create_welcome(ui, folder) : MenuScreen::create(ui, {.folder = folder});
    if (!menu) {
        return std::unexpected(menu.error());
    }

    menu->show_world(menu_world(game_folder, backend, device, swapchain, window));
    // The Welcome page has no stage, and the menu after it builds its own.
    if (!welcome) {
        menu->show_stage(menu_stage(game_folder, backend, device, swapchain), ui);
    }

    return Screen(std::move(*menu));
}

// The menu's volumes and a match's, and whether the sound plays on in the
// background, heard on the app's sound.
void hear_sound_settings(AppSound& sound, const Settings::Sound& settings) {
    sound.set_sounds_volume(settings.ui_audio);
    sound.set_music_volume(settings.ui_music);
    sound.set_game_volume(settings.game_volume);
    sound.set_game_music_volume(settings.game_music);
    sound.set_heard_in_background(settings.in_background);
}

// One of the lobby's Teams controls, on the game hosted: the control to
// light then, when another.
std::optional<std::string> change_team(HostGame& game, const TeamStep& step, rmlui::UI& ui) {
    const std::int32_t by = step.way == match_setup::StepWay::UP ? 1 : -1;
    switch (step.change) {
    case TeamChange::OPEN:
        return game.open_team(step.team, ui);
    case TeamChange::COLOUR:
        game.step_colour(by, ui);
        break;
    case TeamChange::WORMS:
        game.step_worms(by, ui);
        break;
    case TeamChange::HANDICAP:
        game.step_handicap(by, ui);
        break;
    case TeamChange::REMOVE:
        return game.take_out_team(ui);
    }

    return std::nullopt;
}

// Whether it is 25 December by the local clock, when WA.exe's new random
// map takes the snow theme.
bool christmas_today() {
    const std::optional<sdl::CalendarDay> today = sdl::local_day();
    return today && assets::christmas_day(today->month, today->day);
}

// `settings` with `folder` as the game's: the settings as the Settings
// sections show them, with the run's folder in place of the one they keep.
Settings with_folder(const Settings& settings, const std::filesystem::path& folder) {
    Settings shown = settings;
    shown.game.folder = folder;
    return shown;
}

}  // namespace

RunningApp::RunningApp(sdl::Video&& video, sdl::Gamepads&& gamepads, sdl::Window&& window, sdl::GpuDevice&& device,
                       sdl::Swapchain&& swapchain, rmlui::UI&& ui, Screen&& screen, const Settings& settings,
                       const std::filesystem::path& game_folder, const std::filesystem::path& pages_folder,
                       AppSound&& sound, wormnet::GameListOptions&& wormnet_options, HostingOptions&& hosting)
    : video_(std::move(video))
    , gamepads_(std::move(gamepads))
    , window_(std::move(window))
    , device_(std::move(device))
    , swapchain_(std::move(swapchain))
    , ui_(std::move(ui))
    , join_games_(std::move(wormnet_options))
    , host_game_(std::move(hosting), settings.hosting.wormnat2)
    , screen_(std::move(screen))
    , settings_(settings)
    , game_folder_(game_folder)
    , pages_folder_(pages_folder)
    , toast_(pages_folder / TOAST_PAGE)
    , match_mark_(pages_folder / MATCH_MARK_PAGE)
    , simultaneous_hud_(pages_folder / SIMULTANEOUS_HUD_PAGE)
    , please_wait_("please-wait", pages_folder / PLEASE_WAIT_PAGE, rmlui::PageLayer::DIALOG)
    , loading_spinner_("loading-spinner", pages_folder / LOADING_SPINNER_PAGE, rmlui::PageLayer::OVERLAY)
    , sound_(std::move(sound)) {}

std::expected<RunningApp, std::string> RunningApp::create(AppOptions&& options) {
    auto [settings, game_folder, visibility, match, first_run, wormnet_options, hosting] = std::move(options);
    // A file's volumes are in range already; ones given from code are held
    // there before the page shows them or a step starts from them.
    Settings checked = settings;
    for (const Settings::Sound::Volume which : Settings::Sound::VOLUMES) {
        int& volume = checked.sound.volume(which);
        volume = Settings::Sound::held(volume);
    }

    // The games to join are asked for with the player's name.
    wormnet_options.name = checked.player.name;

    sdl::Video video;
    if (!video.held()) {
        return std::unexpected(sdl::last_error());
    }

    spdlog::info("WORMHEAD on SDL {}, video driver {}", sdl::version(), sdl::video_driver());

    // Without the gamepads the app still runs on the keyboard and the mouse.
    sdl::Gamepads gamepads;

    const Settings::Window& wanted = checked.window;
    const auto state = wanted.maximized ? sdl::WindowState::MAXIMIZED : sdl::WindowState::NORMAL;
    const auto mode = wanted.fullscreen ? sdl::WindowMode::FULLSCREEN : sdl::WindowMode::WINDOWED;
    auto window = sdl::create_window(WINDOW_TITLE, wanted.width, wanted.height, state, mode,
                                     {.name = wanted.screen, .id = wanted.screen_id});
    if (!window) {
        return std::unexpected(window.error());
    }

    spdlog::info("window {}x{}{}{}, on screen {}", wanted.width, wanted.height, wanted.maximized ? ", maximized" : "",
                 wanted.fullscreen ? ", fullscreen" : "", sdl::window_screen(*window).name);

    // A driver kept that doesn't start here, as one from another computer,
    // leaves SDL to pick, and the setting picks no more.
    auto gpu_device = sdl::create_gpu_device(checked.window.gpu_driver);
    const bool driver_dropped = !gpu_device && !checked.window.gpu_driver.empty();
    if (driver_dropped) {
        spdlog::warn("the GPU driver {} doesn't start, so SDL picks one: {}", checked.window.gpu_driver,
                     gpu_device.error());
        checked.window.gpu_driver.clear();
        gpu_device = sdl::create_gpu_device();
    }

    if (!gpu_device) {
        return std::unexpected(gpu_device.error());
    }

    spdlog::info("GPU driver {}, debug layer {}", sdl::gpu_driver(*gpu_device), sdl::GPU_DEBUG_LAYER ? "on" : "off");

    auto swapchain = sdl::create_swapchain(*gpu_device, *window);
    if (!swapchain) {
        return std::unexpected(swapchain.error());
    }

    // A new swapchain's frames have vsync. A GPU that can't leave it keeps
    // it, and the settings say so, as the Display section shows them.
    if (!wanted.vsync) {
        if (const auto off = sdl::set_vsync(*swapchain, false); !off) {
            spdlog::warn("vsync stays on: {}", off.error());
            checked.window.vsync = true;
        }
    }

    auto ui = rmlui::UI::create(*gpu_device, *swapchain);
    if (!ui) {
        return std::unexpected(ui.error());
    }

    ui->set_scale(Settings::UI::pixels_a_dp(checked.ui.scale));

    const auto folder = sdl::base_folder();
    if (!folder) {
        return std::unexpected(folder.error());
    }

    for (const char* file : FONT_FILES) {
        if (const auto font = ui->load_font(*folder / file); !font) {
            return std::unexpected(font.error());
        }
    }

    // Made once, before the menu's pages that read them, with the run's
    // folder as shown_settings gives it.
    if (const auto model = add_settings_model(*ui, with_folder(checked, game_folder)); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_replays_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_sections_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_version_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = Toast::add_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = SimultaneousHud::add_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_welcome_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_match_setup_model(*ui, game::MatchScheme{}); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_saved_teams_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_team_editor_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_scheme_rules_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_map_editor_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_map_library_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_scheme_weapons_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_join_game_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_host_game_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    if (const auto model = add_lobby_model(*ui); !model) {
        return std::unexpected(model.error());
    }

    // A match given to play goes first: the first run's page waits for the
    // menu.
    const bool welcome = first_run.has_value() && !match;
    const std::optional<std::filesystem::path> found = welcome && first_run ? first_run->found : std::nullopt;
    // The Welcome page's sky is the folder Steam has, read only: the
    // settings' own folder has no game on a first run.
    const std::filesystem::path& world_folder = found && has_game_files(*found) ? *found : game_folder;
    auto screen = first_screen(*ui, *folder, world_folder, std::move(match), checked.match, checked.controls.bindings,
                               checked.window.backend, welcome, *gpu_device, *swapchain, *window);
    if (!screen) {
        return std::unexpected(screen.error());
    }

    std::optional<WelcomeShown> welcome_shown;
    if (welcome && std::holds_alternative<MenuScreen>(*screen)) {
        welcome_shown = WelcomeShown{
            .folder = found, .source = FolderSource::STEAM, .check = found ? check_folder(*found) : FolderCheck{}};
        show_welcome(*ui, *welcome_shown);
    }

    // Shown once it has all to draw its first frame, where it goes: until the
    // GPU is up, a shown window is an empty frame.
    if (visibility == sdl::Visibility::SHOWN) {
        if (const auto shown = sdl::show_window(*window); !shown) {
            return std::unexpected(shown.error());
        }
    }

    // Last, so a run that fails before here opens no audio device. A folder
    // chosen in the General section takes the run's place. The menu's music
    // plays while the menu shows, at the settings' volumes.
    AppSound sound(game_folder);
    hear_sound_settings(sound, checked.sound);
    // A window that opens behind another one hears no focus event, so the
    // music starts silent there, as WA's does.
    sound.set_focused(sdl::has_keyboard_focus(*window));
    sound.set_menu_shown(std::holds_alternative<MenuScreen>(*screen));
    RunningApp app(std::move(video), std::move(gamepads), std::move(*window), std::move(*gpu_device),
                   std::move(*swapchain), std::move(*ui), std::move(*screen), checked, game_folder, *folder,
                   std::move(sound), std::move(wormnet_options), std::move(hosting));
    app.welcome_ = std::move(welcome_shown);
    app.in_front_ = sdl::has_keyboard_focus(app.window_);
    app.gpu_driver_ = sdl::gpu_driver(app.device_);
    app.gpu_drivers_ = sdl::gpu_drivers();
    if (driver_dropped) {
        app.settings_changed_ = true;
    }

    app.read_builtin_schemes();
    app.show_screens_now();
    app.show_renderers_now();
    app.make_lens_early();
    return app;
}

bool RunningApp::wakes_minimized() const { return !std::holds_alternative<MenuScreen>(screen_) || serves_players(); }

void RunningApp::handle_events() {
    if (!running_) {
        wait_for_wormnet();
        return;
    }

    // The Map editor's Import set its work in an earlier call, and the loop
    // drew a frame since (main.cc), which showed the work's line.
    do_import_work();

    // A minimized window draws no frame to pace the loop, so the loop sleeps
    // here until something happens, in place of spinning. A recording goes
    // on while minimized, and a game hosted or joined answers its players,
    // so those sleep an engine frame's time at most.
    auto event = sdl::is_minimized(window_)
                     ? sdl::wait_event(gamepads_, minimized_wake(sdl::ticks(), wakes_minimized()))
                     : sdl::poll_event(gamepads_);
    while (event) {
        std::visit([this](const auto& happened) { handle(happened); }, *event);
        handle_ui_requests();
        // What comes after a quit goes unheard.
        if (!running_) {
            break;
        }

        event = sdl::poll_event(gamepads_);
    }

    if (!running_) {
        wait_for_wormnet();
        return;
    }

    repeat_gamepad();
    handle_ui_requests();

    if (const auto* match = std::get_if<MatchScreen>(&screen_); match != nullptr && match->left()) {
        leave_match();
    }

    follow_loading(false);
    follow_screen();
}

void RunningApp::follow_screen() {
    follow_match_window();
    // The menu a match loads from is kept as it was, for it to come back to
    // when the match doesn't load: while it is away, the Replays page would
    // count as gone, and read its list again on the way back, losing the row
    // marked as one that doesn't play.
    if (!std::holds_alternative<LoadingScreen>(screen_)) {
        follow_replays_page();
        follow_map_pages();
        follow_team_editor();
        follow_weapons_page();
    }

    // The music follows the screen shown, whatever put it there: it stops
    // as a match takes the menu's place and starts over after it, and plays
    // on under a match loading in the modern way, as the menu does. The
    // match's sounds are heard while it loads and while it shows, until it
    // ends.
    const auto* shown = std::get_if<MatchScreen>(&screen_);
    const auto* loading = std::get_if<LoadingScreen>(&screen_);
    if (shown == nullptr || !shown->match().simultaneous() || shown->match().end()) {
        simultaneous_hud_.follow(ui_, {});
    }
    sound_.set_menu_shown(std::holds_alternative<MenuScreen>(screen_) || (loading != nullptr && loading->modern()));
    sound_.hear_match(shown != nullptr ? shown->match().sound() : loading != nullptr ? loading->sound() : nullptr);
    please_wait_.follow(ui_, loading != nullptr && loading->shows_please_wait());
    loading_spinner_.follow(ui_, loading != nullptr && loading->modern());

    // The menu opens over the match it loaded, and goes once it has, or
    // with the match; the menu closes in over the match left, which goes
    // once it has, or as another screen takes the menu's place.
    if (entrance_ && (std::holds_alternative<MenuScreen>(screen_) || entrance_->done(now_ms_))) {
        entrance_.reset();
    }

    if (exit_ && (!std::holds_alternative<MenuScreen>(screen_) || exit_->closed(now_ms_))) {
        exit_.reset();
    }
}

void RunningApp::follow_replays_page() {
    const auto* menu = std::get_if<MenuScreen>(&screen_);
    const bool shown = menu != nullptr && menu->page() == menu::MenuPage::REPLAYS;
    if (shown && !replays_shown_) {
        const bool has_game = has_game_files(game_folder_);
        replays_ = has_game ? game::list_replays(game_folder_) : std::vector<game::ReplayEntry>();
        for (game::ReplayEntry& entry : std::span(replays_).first(std::min(replays_.size(), MOST_REPLAYS_LISTED))) {
            entry.too_old = game::read_logic_version(entry.file).transform(game::too_old).value_or(false);
        }

        replay_facts_.clear();
        refused_row_.reset();
        show_replays(ui_, {.has_game = has_game, .entries = replays_});
        replays_shown_ = true;
        // The row lit is the recording lit or played last, found by its file
        // as the list read again may have moved it, or else the first, so
        // the card tells about a recording from the start.
        const std::size_t listed = std::min(replays_.size(), MOST_REPLAYS_LISTED);
        const auto lit = std::ranges::find(replays_, std::exchange(lit_file_, {}), &game::ReplayEntry::file);
        const auto found = static_cast<std::size_t>(std::distance(replays_.begin(), lit));
        const std::size_t row = found < listed ? found : 0;
        if (row < listed) {
            // The rows are there from the update after the list is set.
            ui_.refresh();
            if (MenuScreen::focus(ui_, replay_row_id(row))) {
                follow_lit_row();
            }
        }
    }

    // Off the page no map is wanted: none is read beside a match set up.
    if (!shown && replays_shown_) {
        replay_maps_.want_none();
    }

    replays_shown_ = shown;
}

void RunningApp::follow_map_pages() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    // The page's map and the one kept built beside it, compared where they
    // are: a picture map's file is large, so it is copied only as it changes.
    const game::MatchMapSource first_map = game::seeded_map(0);
    const std::optional<game::MatchMapSource> nothing_kept;
    std::optional<game::MatchMapSource> library_map;
    std::string_view model;
    const game::MatchMapSource* source = nullptr;
    const std::optional<game::MatchMapSource>* kept = &nothing_kept;
    if (menu != nullptr && menu->page() == menu::MenuPage::MATCH_SETUP) {
        if (!menu->choices().map) {
            menu->new_map(sdl::random_bits(), ui_);
        }

        model = MATCH_SETUP_MODEL;
        source = menu->choices().map ? &*menu->choices().map : &first_map;
    } else if (menu != nullptr && menu->page() == menu::MenuPage::MAP_EDITOR && menu->map_edit()) {
        // The match's map stays built, for Back to find it.
        model = MAP_EDITOR_MODEL;
        source = &menu->map_edit()->source();
        kept = &menu->choices().map;
    } else if (menu != nullptr && menu->page() == menu::MenuPage::MAP_LIBRARY && menu->library_lit()) {
        model = MAP_LIBRARY_MODEL;
        library_map = *menu->library_lit();
        source = &*library_map;
        kept = &menu->choices().map;
    }

    if (source != nullptr && map_shown_ && map_shown_->model == model && map_shown_->source == *source &&
        map_shown_->kept == *kept) {
        return;
    }

    std::optional<MapShown> wanted;
    if (source != nullptr) {
        wanted = MapShown{.model = model, .source = *source, .kept = *kept};
        spdlog::debug("the {} model builds: {}", model, std::get<std::string>(map_kind_values(*source).at("map_kind")));
    }

    if (wanted) {
        match_maps_.want(wanted->source, game_folder_, wanted->kept);
        // A page just shown is blank until its map is built, but the Map
        // editor, which opens on the match's map, shows that one's picture;
        // a page whose map changed keeps the picture before it.
        const bool same_page = map_shown_ && map_shown_->model == wanted->model;
        const auto* built = match_maps_.built();
        if (built == nullptr && !same_page && wanted->kept) {
            built = match_maps_.kept();
        }

        if (built != nullptr || !same_page) {
            show_match_map(ui_, wanted->model, built);
        }
    }

    map_shown_ = std::move(wanted);
}

// What the match's Escape menu asked: the window minimised, as its
// SC_MINIMIZE does, and the game volume its slider set, kept as the
// Settings page's is.
void RunningApp::follow_escape_menu(MatchScreen& match) {
    if (match.take_minimise()) {
        if (const auto minimised = sdl::minimize_window(window_); !minimised) {
            spdlog::warn("the window doesn't minimise: {}", minimised.error());
        }
    }

    if (const auto volume = match.take_volume()) {
        set_volume(Settings::Sound::Volume::GAME_VOLUME, *volume);
    }
}

void RunningApp::follow_simultaneous_hud(MatchScreen* match) {
    if (match == nullptr || !match->match().simultaneous()) {
        simultaneous_hud_.follow(ui_, {});
        return;
    }

    const std::optional<game::MatchEnd> end = match->match().end();
    if (end) {
        simultaneous_hud_.follow(ui_, {});
    } else {
        simultaneous_hud_.follow(ui_, {.remaining_ms = match->simultaneous_round_remaining_ms(),
                                       .waiting = match->waiting_for_others(),
                                       .recording = match->recording_round()});
    }

    if (end == game::MatchEnd::HOST_LOST) {
        return;
    }

    if (const std::vector<protocol::session::RoundFault> faults = match->take_new_round_faults(); !faults.empty()) {
        std::vector<RoundFaultNotice> notices;
        notices.reserve(faults.size());
        for (const protocol::session::RoundFault& fault : faults) {
            notices.push_back(
                {.peer = fault.peer, .name = match->match().online_peer_name(fault.peer), .fault = fault.fault});
        }

        toast_.show_next(round_fault_toast(notices));
    }

    if (const std::vector<std::uint8_t> parted = match->take_parted_peers(); !parted.empty()) {
        std::vector<std::string> names;
        names.reserve(parted.size());
        for (const std::uint8_t peer : parted) {
            names.push_back(player_label(peer, match->match().online_peer_name(peer)));
        }

        toast_.show_next(parted_toast(names));
    }

    if (const std::optional<LostTurn> lost = match->take_lost_turn()) {
        toast_.show_next(lost_turn_toast(*lost));
    }
}

void RunningApp::follow_match_window() {
    auto* match = std::get_if<MatchScreen>(&screen_);
    if (match != nullptr) {
        match->set_minimized(sdl::is_minimized(window_), game_input_.devices());
    }

    // SDL sends typed text only while text input is on.
    if (const bool typing = match != nullptr && match->match().typing(); typing != chat_typing_) {
        chat_typing_ = typing;
        if (const auto done = typing ? sdl::start_text_input(window_.get()) : sdl::stop_text_input(window_.get());
            !done) {
            spdlog::warn("the chat line {} typed text: {}", typing ? "gets no" : "goes on getting", done.error());
        }
    }

    // A match holds the mouse whether it is played or a recording is
    // watched, as the game's window does: the mouse moves the camera in both.
    // The devices let go of the cursor while the window is minimized.
    const bool hold = match != nullptr && game_input_.devices().window().captured;
    if (hold == mouse_held_) {
        return;
    }

    mouse_held_ = hold;
    if (const auto held = sdl::hold_mouse(window_, hold); !held) {
        spdlog::warn("the window doesn't {} the mouse: {}", hold ? "hold" : "let go of", held.error());
    }
}

void RunningApp::follow_team_editor() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || menu->page() != menu::MenuPage::TEAM_EDITOR || !menu->team_edit()) {
        // Opened again, the editor reads the files again.
        pictured_team_.reset();
        return;
    }

    if (pictured_team_ && editor_pictures(*pictured_team_) == editor_pictures(menu->team_edit()->team())) {
        return;
    }

    // The editor opens on a saved team, so only with the game's folder.
    if (!has_game_files(game_folder_)) {
        return;
    }

    // As it opens, the editor lists User\Graves, as the game's does, and
    // reads the built-in graves' pictures once for all its steps.
    const filesystem::GameFolder folder(game_folder_);
    if (!pictured_team_) {
        editor_graves_ = game::built_in_grave_icons(folder);
        const bool flag_lost = menu->list_team_flags(game::flags(folder));
        if (flag_lost) {
            spdlog::info("the team's flag isn't listed: it takes {}", game::DEFAULT_FLAG);
        }

        const bool grave_lost = menu->list_own_graves(game::own_graves(folder), ui_);
        if (grave_lost) {
            spdlog::info("the team's own grave is gone from User\\Graves: the editor shows Gravestone 1");
        }

        if (flag_lost || grave_lost) {
            // As the game's editor opens, it changes the team in its store,
            // which the next save writes, whether this one saves or not.
            const game::TeamEdit& edit = menu->team_edit().value();
            if (team_store_ && !edit.is_new()) {
                team_store_->hold(edit.place(), edit.team());
                menu->saved_teams_held(team_store_->teams());
            }
        }

        // The team takes its voice and fanfare only as it saves, so they are
        // listed after the store holds what opening changed.
        menu->list_team_sounds(game::speech_banks(folder), game::fanfares(folder), ui_);
    }

    // Still shown: listing changes the team, not whether there is one.
    const assets::Team& team = menu->team_edit().value().team();
    show_editor_pictures(ui_, folder, editor_graves_, team);
    pictured_team_ = team;
}

void RunningApp::follow_weapons_page() {
    const auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || menu->page() != menu::MenuPage::SCHEME_WEAPONS || weapon_icons_folder_ == game_folder_) {
        return;
    }

    // Read once a folder: one without WA.exe shows no icons, as do the
    // icons of another before it.
    weapon_icons_folder_ = game_folder_;
    const auto program =
        game_folder_.empty() ? std::nullopt : filesystem::GameFolder(game_folder_).read(match_setup::GAME_PROGRAM_FILE);
    show_weapon_icons(ui_, program ? std::span<const std::uint8_t>(*program) : std::span<const std::uint8_t>());
}

void RunningApp::follow_lit_row() {
    // Only the row lit last shows: the rows the pointer crossed on the way
    // aren't read.
    std::optional<std::size_t> lit;
    std::optional<std::string> setup_lit;
    std::optional<std::string> settings_lit;
    std::optional<std::size_t> library_lit;
    for (rmlui::ShownText& shown : ui_.take_shown()) {
        if (replays_shown_ && shown.model == REPLAYS_MODEL && shown.name == "lit") {
            lit = replay_chosen(shown.text);
        }

        if (shown.model == MATCH_SETUP_MODEL && shown.name == "about") {
            setup_lit = std::move(shown.text);
            continue;
        }

        if (shown.model == JOIN_GAME_MODEL && shown.name == "lit") {
            join_games_.light(shown.text);
        }

        if (shown.model == MAP_LIBRARY_MODEL && shown.name == "lit") {
            library_lit = library_map_lit(shown.text);
        }

        if (shown.model == SETTINGS_MODEL && shown.name == "about") {
            settings_lit = std::move(shown.text);
        }
    }

    // Another control lit, or the General section left, the Reset all
    // settings button asks again from the start: a press on the section shown
    // again later is never the second.
    const auto* shown_menu = std::get_if<MenuScreen>(&screen_);
    const bool on_general = shown_menu != nullptr && shown_menu->page() == menu::MenuPage::SETTINGS_GENERAL;
    if (!on_general || (settings_lit && *settings_lit != RESET_ABOUT)) {
        set_reset_step(ResetStep::NONE);
    }

    if (auto* menu = std::get_if<MenuScreen>(&screen_); menu != nullptr) {
        if (setup_lit) {
            menu->follow_lit_control(*setup_lit, ui_);
        }

        menu->follow_lit_weapon(ui_);
        menu->follow_typing(ui_);
        menu->follow_focus(ui_);
        if (library_lit) {
            light_library_map(*library_lit);
        }
    }

    if (!lit || *lit >= replays_.size()) {
        return;
    }

    lit_file_ = replays_[*lit].file;
    // A file is read once a list, so going back to a row costs nothing.
    auto facts = replay_facts_.find(*lit);
    if (facts == replay_facts_.end()) {
        facts = replay_facts_.emplace(*lit, game::read_replay_facts(replays_[*lit].file)).first;
    }

    show_replay_card(ui_, replays_, *lit, facts->second);
    // The map shows once it is read, from a frame to come.
    const std::filesystem::path& file = replays_[*lit].file;
    // A recording's map is set up as its match is, with the game's built-ins.
    if (const auto& builtins = game_builtins(); builtins) {
        replay_maps_.want(file, game_folder_, *builtins);
    } else {
        replay_maps_.want_none();
    }

    if (const auto* map = replay_maps_.read(file)) {
        show_replay_map(ui_, *map);
    }
}

std::uint32_t RunningApp::library_map_seed(std::string_view name) const {
    return match_setup::named_map_seed(filesystem::GameFolder(game_folder_), name, sdl::random_bits());
}

void RunningApp::light_library_map(std::size_t place) {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || menu->page() != menu::MenuPage::MAP_LIBRARY) {
        return;
    }

    // A seed is picked only for a map that takes one as it is lit.
    const std::optional<std::string_view> wanted = menu->library_seed_wanted(place);
    menu->light_library_map(place, wanted ? std::optional(library_map_seed(*wanted)) : std::nullopt);
    follow_map_pages();
}

void RunningApp::host_at(std::size_t row) {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    const std::optional<HostPlace> place = join_games_.host_place(row);
    if (menu == nullptr || menu->page() != menu::MenuPage::JOIN_GAME || !place) {
        return;
    }

    host_game_.choose_place(*place, settings_.player.name, ui_);
    carry_out(menu->apply_action(menu::OPEN_HOST_GAME, ui_));
}

void RunningApp::join_at(std::size_t row) {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    const std::optional<wormnet::ListedGame> game = join_games_.game_at(row);
    if (menu == nullptr || menu->page() != menu::MenuPage::JOIN_GAME || !game) {
        return;
    }

    const auto& builtins = game_builtins();
    if (!builtins) {
        spdlog::info("couldn't join the game {}: {}", game->name, unread_schemes_text(builtins.error()));
        toast_.show(
            ui_, {.heading = "You couldn't join", .name = game->name, .reason = unread_schemes_text(builtins.error())});
        return;
    }

    if (const auto refused = joined_game_.join(*game, settings_.player.name, *builtins, sdl::random_bits(), ui_)) {
        toast_.show(ui_, *refused);
        return;
    }

    menu->follow_lobby_wormhead(false, ui_);
    carry_out(menu->apply_action(menu::OPEN_LOBBY, ui_));
}

void RunningApp::play_replay(std::size_t row) {
    if (row >= replays_.size()) {
        return;
    }

    // A row that didn't play is not set up again until the list is read
    // again, since a held Enter would set it up with every repeat; each
    // press on it says why again.
    if (row == refused_row_) {
        toast_.show(ui_, refused_);
        return;
    }

    // A recording's scheme may be a built-in, which the game's WA.exe holds.
    const auto& game_schemes = game_builtins();
    if (!game_schemes) {
        spdlog::warn("the replay doesn't play: {}", unread_schemes_text(game_schemes.error()));
        toast_.show(ui_, refused_words(replays_[row], unread_schemes_text(game_schemes.error())));
        return;
    }

    load_match(
        [file = replays_[row].file, folder = game_folder_, builtins = *game_schemes,
         bindings = settings_.controls.bindings](const game::MatchLoadSteps& steps) {
            return game::Match::load(file, folder, builtins, bindings, steps);
        },
        {.replay_row = row});
}

void RunningApp::start_match() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    const auto refuse = [this](std::string_view reason) {
        spdlog::warn("the match doesn't start: {}", reason);
        toast_.show(ui_, {.heading = "This match doesn't start", .name = {}, .reason = sentence(reason)});
    };

    // Without the game's folder, the working folder isn't read in its place.
    if (!has_game_files(game_folder_)) {
        refuse("choose Worms Armageddon's folder in Settings to play.");
        return;
    }

    const auto& game_schemes = game_builtins();
    if (!game_schemes) {
        refuse(unread_schemes_text(game_schemes.error()));
        return;
    }

    const MatchChoices& choices = menu->choices();
    const game::PlayedRound* last = menu->rounds() && offline_ ? offline_->last() : nullptr;
    const bool next_round = last != nullptr;
    std::vector<std::uint8_t> wormhead_rules;
    if (!next_round) {
        if (choices.scheme.wormhead_rules().turn_mode == assets::WormheadTurnMode::SIMULTANEOUS) {
            refuse("simultaneous turns are only for online WORMHEAD lobbies.");
            return;
        }

        if (choices.scheme.has_wormhead_rules()) {
            const auto encoded = assets::write_wormhead_rules(choices.scheme.wormhead_rules());
            if (!encoded || !match_setup::plays_wormhead_rules(*encoded)) {
                refuse("this scheme's WORMHEAD rules are not playable in local matches.");
                return;
            }

            wormhead_rules = *encoded;
        }
    }

    if (choices.teams.teams().size() < MATCH_LEAST_TEAMS) {
        refuse("a match needs two teams or more: add them under Teams.");
        return;
    }

    // Between the rounds of an offline match its next round goes on from the
    // last, on the choices of its first; else the match Match setup shows
    // starts, and its map is a new one until Match setup has rolled one.
    if (!next_round) {
        offline_.emplace(game::LocalChoices{.scheme = choices.scheme,
                                            .teams = choices.teams,
                                            .map = choices.map.value_or(game::seeded_map(sdl::random_bits())),
                                            .rolling_seed = sdl::random_bits(),
                                            .wormhead_rules = std::move(wormhead_rules)});
    }

    const OfflineMatch& offline = offline_.value();
    // The loading's thread starts from copies of its own.
    std::optional<game::PlayedRound> previous = next_round ? std::optional(*last) : std::nullopt;
    load_match(
        [local = offline.choices(), before = std::move(previous), played = offline.played(), folder = game_folder_,
         builtins = *game_schemes, bindings = settings_.controls.bindings](const game::MatchLoadSteps& steps) {
            return before ? game::Match::start_next(local, *before, played, folder, builtins, bindings, steps)
                          : game::Match::start(local, folder, builtins, bindings, steps);
        },
        {.replay_row = std::nullopt, .next_round = next_round});
}

void RunningApp::load_match(game::MatchLoading::SetUp&& set_up, const LoadingFor& loading_for) {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    const auto size = sdl::pixel_size(window_);
    if (menu == nullptr || !size) {
        return;
    }

    keep_menu_choices();
    loading_for_ = loading_for;
    show_loading(std::move(*menu), game::MatchLoading(std::move(set_up), size->width, LOADING_FILL_MS), *size);
}

void RunningApp::show_loading(MenuScreen&& menu, game::MatchLoading&& loading, const sdl::PixelSize& size) {
    const bool modern = modern_loading() && lens() != nullptr;
    if (modern) {
        spdlog::info("the match comes in the modern way");
    }

    screen_.emplace<LoadingScreen>(LoadingScreen::create(std::move(menu), std::move(loading), game_folder_, device_,
                                                         sdl::swapchain_format(swapchain_), size,
                                                         settings_.window.backend, ui_, modern));
}

bool RunningApp::modern_loading() const {
    return settings_.window.modern_loading && settings_.window.backend == game::DrawBackend::SDL;
}

const gpu::Lens* RunningApp::lens() {
    if (!lens_) {
        lens_.emplace(gpu::Lens::create(device_, sdl::swapchain_format(swapchain_)));
        if (!*lens_) {
            spdlog::warn("matches load on WA's loading screen and fade out to black: {}", lens_->error());
        }
    }

    return *lens_ ? &**lens_ : nullptr;
}

void RunningApp::make_lens_early() {
    if (modern_loading()) {
        static_cast<void>(lens());
    }
}

std::optional<Porthole> RunningApp::match_entrance(LoadingScreen& loading) {
    const gpu::Lens* through = lens();
    const auto size = sdl::pixel_size(window_);
    if (through == nullptr || !size) {
        return std::nullopt;
    }

    auto entrance = Porthole::create(device_, sdl::swapchain_format(swapchain_), *size, *through, Porthole::Way::OPENS);
    if (!entrance) {
        spdlog::warn("the match comes in without the menu opening over it: {}", entrance.error());
        return std::nullopt;
    }

    if (const auto drawn = draw_menu(loading, *entrance); !drawn) {
        spdlog::warn("the match comes in without the menu opening over it: the menu isn't drawn on its picture: {}",
                     drawn.error());
        return std::nullopt;
    }

    return std::move(*entrance);
}

std::expected<void, std::string> RunningApp::draw_menu(LoadingScreen& loading, const Porthole& entrance) {
    auto buffer = sdl::CommandBuffer::acquire(device_);
    if (!buffer) {
        return std::unexpected(buffer.error());
    }

    // As on the screen: the clear, the menu's world, then its pages.
    const sdl::SwapchainTexture picture = entrance.picture();
    auto pass = sdl::begin_clear_pass(*buffer, picture, CLEAR_COLOUR);
    if (!pass) {
        return std::unexpected(pass.error());
    }

    pass->reset();
    if (auto drawn = loading.draw(device_, *buffer, picture); !drawn) {
        return drawn;
    }

    update_ui({.width = static_cast<int>(picture.width), .height = static_cast<int>(picture.height)});
    ui_.draw(*buffer, picture);
    entrance.finish_picture(buffer->get());
    return buffer->submit();
}

std::optional<MatchExit> RunningApp::match_exit(MatchScreen& left) {
    // Nothing of a minimized window is on the screen to keep.
    if (!modern_loading() || sdl::is_minimized(window_) || hidden_) {
        return std::nullopt;
    }

    const gpu::Lens* through = lens();
    const auto size = sdl::pixel_size(window_);
    if (through == nullptr || !size) {
        return std::nullopt;
    }

    auto exit = MatchExit::create(device_, sdl::swapchain_format(swapchain_), *size, *through);
    if (!exit) {
        spdlog::warn("the menu shows without closing in over the match: {}", exit.error());
        return std::nullopt;
    }

    if (const auto drawn = draw_match(left, *exit); !drawn) {
        spdlog::warn("the menu shows without closing in over the match: the match isn't drawn on its picture: {}",
                     drawn.error());
        return std::nullopt;
    }

    return std::move(*exit);
}

std::expected<void, std::string> RunningApp::draw_match(MatchScreen& left, const MatchExit& exit) {
    auto buffer = sdl::CommandBuffer::acquire(device_);
    if (!buffer) {
        return std::unexpected(buffer.error());
    }

    // As on the screen: the clear, then the match, which has no pages, and
    // the menu still opening over it when the match is left that soon.
    const sdl::SwapchainTexture picture = exit.match_picture();
    auto pass = sdl::begin_clear_pass(*buffer, picture, CLEAR_COLOUR);
    if (!pass) {
        return std::unexpected(pass.error());
    }

    pass->reset();
    if (auto drawn = left.draw(device_, *buffer, picture); !drawn) {
        return drawn;
    }

    if (entrance_) {
        if (auto drawn = entrance_->draw(buffer->get(), picture, now_ms_); !drawn) {
            return drawn;
        }
    }

    exit.finish_match_picture(buffer->get());
    return buffer->submit();
}

bool RunningApp::loading_round() const {
    return loading_for_.online_round && std::holds_alternative<LoadingScreen>(screen_);
}

void RunningApp::follow_loading(bool wait) {
    auto* loading = std::get_if<LoadingScreen>(&screen_);
    if (loading == nullptr) {
        return;
    }

    loading->follow(in_front_, now_ms_, ui_);
    if (!wait && !loading->done()) {
        return;
    }

    auto match = loading->take();
    auto screen = match ? match_screen(std::move(*match), settings_.match, settings_.controls.bindings,
                                       settings_.window.backend, device_, swapchain_, window_)
                        : std::expected<MatchScreen, std::string>(std::unexpected(match.error()));
    if (!screen) {
        entrance_.reset();
        screen_.emplace<MenuScreen>(loading->take_menu(ui_));
        if (loading_for_.online_round) {
            round_not_started(screen.error());
            return;
        }

        if (const auto row = loading_for_.replay_row) {
            const std::filesystem::path& file = replays_[*row].file;
            spdlog::warn("{} doesn't play: {}", utils::utf8_text(file.filename()), screen.error());
            refused_ = refused_words(replays_[*row], screen.error());
            refused_row_ = row;
            toast_.show(ui_, refused_);
            return;
        }

        spdlog::warn("the match doesn't start: {}", screen.error());
        toast_.show(ui_, {.heading = "This match doesn't start", .name = {}, .reason = sentence(screen.error())});
        return;
    }

    if (loading->modern()) {
        // The menu as it shows now opens over the match, which plays beneath
        // it in full colour from its first frame. Without the spinner on its
        // picture, and with its pages gone from the screen. The match keeps
        // its colour as its round ends too: the menu closes in over it as it
        // is left.
        loading_spinner_.follow(ui_, false);
        entrance_ = match_entrance(*loading);
        if (entrance_) {
            screen->skip_fade_in();
            entrance_->start(now_ms_);
        }

        screen->keep_colour_at_end();

        MenuScreen::hide(ui_);
    }

    if (loading_for_.online_round) {
        // The menu is held while the round plays, its pages hidden.
        game_input_.drop_unread();
        round_menu_.emplace(loading->hold_menu());
        screen_.emplace<MatchScreen>(std::move(*screen));
        return;
    }

    if (const auto row = loading_for_.replay_row) {
        const std::filesystem::path& file = replays_[*row].file;
        spdlog::info("playing {}", utils::utf8_text(file.filename()));
        lit_file_ = file;
    } else {
        // As the second round starts, the first's recording is named for its
        // round.
        if (const auto first = loading_for_.next_round && offline_ ? offline_->take_first_recording() : std::nullopt) {
            if (const auto named = game::name_first_round(game_folder_, *first); !named) {
                spdlog::warn("the first round's recording keeps its name: {}", named.error());
            }
        }

        // The pointer's moves and the text kept while a recording played,
        // which it never read, are none of this match's.
        game_input_.drop_unread();
    }

    MenuScreen::hide(ui_);
    screen_.emplace<MatchScreen>(std::move(*screen));
}

void RunningApp::leave_match() {
    keep_match_look();
    // In the modern way the menu that takes the match's place closes in
    // over the match as it was left, where WA has faded it to black.
    exit_ = match_exit(std::get<MatchScreen>(screen_));
    if (round_menu_) {
        end_round();
        return;
    }

    std::optional<game::SavedRecording> saved = save_recording();

    // From a match this machine played, back to Match setup, as WA goes
    // back to its offline screen, between the match's rounds or once it is
    // over; from a recording, to the Replays page.
    const auto& left = std::get<MatchScreen>(screen_).match();
    const bool live = left.live();
    if (live && left.end() == game::MatchEnd::UNPORTED_STEP) {
        toast_.show(ui_, {.heading = "This match stopped", .name = {}, .reason = std::string(UNPORTED_REASON)});
    }

    std::optional<MatchRounds> rounds = live ? count_offline_round(std::move(saved)) : std::nullopt;
    auto menu = MenuScreen::create(ui_, {.folder = pages_folder_,
                                         .tab = live ? menu::MenuTab::GAME : menu::MenuTab::REPLAYS,
                                         .on_match_setup = live,
                                         .choices = match_choices_,
                                         .rounds = std::move(rounds)});
    if (!menu) {
        // Without its pages the app has nothing to show.
        failure_ = std::format("the menu doesn't show again: {}", menu.error());
        running_ = false;
        return;
    }

    menu->show_world(menu_world(game_folder_, settings_.window.backend, device_, swapchain_, window_));
    menu->show_stage(menu_stage(game_folder_, settings_.window.backend, device_, swapchain_), ui_);
    screen_.emplace<MenuScreen>(std::move(*menu));
}

std::optional<MatchRounds> RunningApp::count_offline_round(std::optional<game::SavedRecording>&& saved) {
    auto& left = std::get<MatchScreen>(screen_);
    std::optional<game::OfflineRoundEnd> end = left.finish_offline(sdl::random_bits());
    std::optional<MatchRounds> rounds =
        offline_ && end ? offline_->count(std::move(*end), std::move(saved)) : std::nullopt;
    // The match-over screen counts the match as it opens. A round that didn't
    // end goes back to the menu and counts nothing.
    if (rounds && rounds->played.match_over) {
        save_statistics(*offline_->last(), offline_->totals());
    }

    // A round that didn't end ends the match, back on Match setup, as the
    // match's last round does.
    if (!rounds || rounds->played.match_over) {
        offline_.reset();
    }

    return rounds;
}

void RunningApp::save_statistics(const game::PlayedRound& last, const game::MatchTotals& totals) {
    if (const auto saved = with_team_store([&](game::TeamStore& store) { return store.count_match(last, totals); });
        !saved) {
        spdlog::warn("the teams' statistics aren't saved: {}", saved.error());
        toast_.show(ui_,
                    {.heading = "The teams' statistics aren't saved", .name = {}, .reason = sentence(saved.error())});
        read_changed_teams();
    }
}

std::optional<game::SavedRecording> RunningApp::save_recording() {
    auto* shown = std::get_if<MatchScreen>(&screen_);
    if (shown == nullptr) {
        return std::nullopt;
    }

    auto saved = shown->save_recording();
    if (!saved) {
        spdlog::warn("the match's recording isn't saved: {}", saved.error());
        toast_.show(ui_, {.heading = "The recording isn't saved", .name = {}, .reason = sentence(saved.error())});
        return std::nullopt;
    }

    return *std::move(saved);
}

void RunningApp::keep_match_look() {
    const auto* shown = std::get_if<MatchScreen>(&screen_);
    const std::optional<game::MatchLook> look = shown != nullptr ? shown->match().look() : std::nullopt;
    if (look && *look != settings_.match) {
        spdlog::info("the match's keys left detail {}, see-through tags {}, replay info {}, energy bars {}",
                     look->detail, look->see_through_tags ? "on" : "off", look->replay_info ? "on" : "off",
                     look->energy_bars ? "in" : "out");
        settings_.match = *look;
        settings_changed_ = true;
    }
}

void RunningApp::play_round() {
    // While a round plays the menu is held, and the screen is its match's.
    auto* menu = std::get_if<MenuScreen>(&screen_);
    const wormnet::LobbyRound* round = lobby_game().round();
    if (menu == nullptr || round == nullptr) {
        return;
    }

    const auto size = sdl::pixel_size(window_);
    auto match = size ? round_match(*round) : std::expected<game::Match, std::string>(std::unexpected(size.error()));
    if (!match) {
        round_not_started(match.error());
        return;
    }

    spdlog::info("a round of the online match starts");
    loading_for_ = {.replay_row = std::nullopt, .next_round = false, .online_round = true};
    show_loading(std::move(*menu), game::MatchLoading(std::move(*match), size->width, LOADING_FILL_MS), *size);
}

void RunningApp::round_not_started(std::string_view reason) {
    spdlog::warn("the round doesn't start: {}", reason);
    if (const auto said = refuse_round(sentence(reason))) {
        toast_.show(ui_, *said);
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            menu->game_ended(ui_);
        }
    }
}

std::expected<game::Match, std::string> RunningApp::round_match(const wormnet::LobbyRound& round) {
    // A later round of the match starts from the round before it.
    std::optional<game::PlayedRound> before = online_.start_round(round.next_round);
    // As the second round starts, the first's recording is named for its round.
    if (const auto first = online_.take_first_recording()) {
        if (const auto named = game::name_first_round(game_folder_, *first); !named) {
            spdlog::warn("the first round's recording keeps its name: {}", named.error());
        }
    }

    // A lobby is opened or joined only with the game's built-ins.
    const auto& builtins = game_builtins();
    if (!builtins) {
        return std::unexpected(unread_schemes_text(builtins.error()));
    }

    return game::Match::start_online({.choices = round.choices,
                                      .links = round.links,
                                      .before = std::move(before),
                                      .rounds_before = round.rounds_before},
                                     game_folder_, *builtins, settings_.controls.bindings);
}

LobbyGame& RunningApp::lobby_game() {
    if (joined_game_.joined()) {
        return joined_game_;
    }

    return host_game_;
}

std::optional<Toast::Words> RunningApp::refuse_round(std::string&& reason) {
    return lobby_game().round_refused(std::move(reason), ui_);
}

void RunningApp::end_round() {
    // Every round of the match is recorded, the first one's names kept for
    // the second's start.
    online_.keep_recording(save_recording());

    auto& left = std::get<MatchScreen>(screen_);
    const bool unported = left.match().end() == game::MatchEnd::UNPORTED_STEP;
    const bool host_lost = left.match().simultaneous() && left.match().end() == game::MatchEnd::HOST_LOST;
    std::optional<Toast::Words> said;
    if (std::optional<game::OnlineRoundEnd> end = left.finish_online(sdl::random_bits())) {
        if (const auto last = online_.count(end->over, std::move(end->played))) {
            save_statistics(*last, online_.totals());
        }

        if (unported) {
            said = refuse_round(std::string(UNPORTED_REASON));
        } else if (host_lost) {
            said = refuse_round(std::string(HOST_LOST_REASON));
        } else {
            said = lobby_game().round_played(*end, ui_);
        }
    }

    screen_.emplace<MenuScreen>(std::move(round_menu_).value());
    round_menu_.reset();
    auto& menu = std::get<MenuScreen>(screen_);
    if (const auto shown = menu.show_again(ui_); !shown) {
        // Without its pages the app has nothing to show.
        failure_ = std::format("the menu doesn't show again: {}", shown.error());
        running_ = false;
        return;
    }

    if (said) {
        toast_.show(ui_, *said);
        menu.game_ended(ui_);
    }
}

void RunningApp::wait_for_wormnet() {
    if (!std::exchange(hidden_, true)) {
        if (const auto hidden = sdl::hide_window(window_); !hidden) {
            spdlog::warn("the window doesn't go as the app stops: {}", hidden.error());
        }
        sound_.set_menu_shown(false);
    }

    while (sdl::poll_event(gamepads_).has_value()) {
        // Nothing pressed now is heard.
    }
}

bool RunningApp::take_settings_changed() { return std::exchange(settings_changed_, false); }

void RunningApp::advance(std::uint64_t now_ms) {
    now_ms_ = now_ms;
    // The menu closes in over the match left from its first frame on:
    // making it again takes a while.
    if (exit_ && !exit_->started()) {
        exit_->start(now_ms);
    }

    if (std::exchange(held_change_, false)) {
        held_change_at_ = now_ms;
    }

    if (held_change_at_ && now_ms >= *held_change_at_ + App::SAVE_DELAY_MS) {
        held_change_at_.reset();
        settings_changed_ = true;
    }

    if (match_maps_.follow() && map_shown_) {
        show_match_map(ui_, map_shown_->model, match_maps_.built());
    }

    const auto* map = replay_maps_.follow();
    if (map != nullptr && replays_shown_) {
        show_replay_map(ui_, *map);
    }

    // The round a match plays ends before the app stops: its session goes
    // before the game whose connections it plays on. A round still loading
    // is loaded first.
    if (!running_ && loading_round()) {
        follow_loading(true);
    }

    if (!running_ && round_menu_) {
        end_round();
    }

    const auto* menu = std::get_if<MenuScreen>(&screen_);
    join_games_.follow(ui_, menu != nullptr && menu->page() == menu::MenuPage::JOIN_GAME, now_ms);
    // The game lives while the Game tab keeps its lobby, or Host a game while
    // it opens on WormNET, or a round of it loads or plays, and the app runs:
    // it carries the round's bytes.
    bool lobby_kept =
        running_ && (round_menu_.has_value() || loading_round() || (menu != nullptr && menu->holds_lobby()));
    if (auto* opening_menu = std::get_if<MenuScreen>(&screen_);
        opening_menu != nullptr && opening_menu->take_opening_cancelled()) {
        host_game_.cancel(ui_);
    }

    const bool on_host = menu != nullptr && menu->page_in(menu::MenuTab::GAME) == menu::MenuPage::HOST_GAME;
    const bool host_kept = lobby_kept || (running_ && on_host && host_game_.opening());
    if (const auto said = host_game_.follow(ui_, host_kept, now_ms)) {
        toast_.show(ui_, *said);
    }

    if (running_ && on_host && host_game_.opened()) {
        if (auto* opening_menu = std::get_if<MenuScreen>(&screen_)) {
            opening_menu->follow_lobby_wormhead(host_game_.wormhead_lobby(), ui_);
            opening_menu->follow_lobby_scheme(host_game_.scheme(), ui_);
            opening_menu->open_hosted_lobby(ui_);
            lobby_kept = true;
        }
    }

    if (const auto said = joined_game_.follow(ui_, lobby_kept, now_ms)) {
        toast_.show(ui_, *said);
        // As WA.exe's lobby does once a join failed, the games are read
        // again: the game may be gone.
        join_games_.read_again();
        if (auto* joined = std::get_if<MenuScreen>(&screen_)) {
            joined->game_ended(ui_);
        }
    }

    if (auto* holding = std::get_if<MenuScreen>(&screen_); holding != nullptr && lobby_kept) {
        holding->follow_lobby_teams(lobby_game().teams(), ui_);
        holding->follow_lobby_map(
            LobbyMap{.name = host_game_.map_name(), .seed = host_game_.map_seed(), .own = host_game_.own_map()});
        holding->follow_lobby_wormhead(!joined_game_.joined() && host_game_.wormhead_lobby(), ui_);
        if (!joined_game_.joined()) {
            holding->follow_lobby_scheme(host_game_.scheme(), ui_);
        }
    }

    if (auto* asking = std::get_if<MenuScreen>(&screen_)) {
        const bool still_on_host = asking->page_in(menu::MenuTab::GAME) == menu::MenuPage::HOST_GAME;
        asking->follow_opening_window(running_ && still_on_host && host_game_.opening(), ui_);
        asking->follow_password_window(lobby_kept ? joined_game_.password_window() : PasswordWindow{}, ui_);
        // Between rounds a leave ends a match: back asks first.
        asking->ask_before_leaving(lobby_kept && lobby_game().between_rounds(), ui_);
        asking->follow_removable_players(lobby_kept ? host_game_.removable_players() : std::vector<std::string>(), ui_);
    }

    if (lobby_kept) {
        play_round();
    }

    // What a toast tells is for the player to see, so its time waits while the
    // window is minimised.
    if (!sdl::is_minimized(window_)) {
        toast_.follow(ui_, now_ms);
    }

    if (fallback_pending_ && !toast_.shown()) {
        toast_.show(ui_, {.heading = "Switched to palette rendering",
                          .name = {},
                          .reason = "The GPU couldn't set up full-colour rendering. You can keep playing."});
        fallback_pending_ = false;
        fallback_shown_ = true;
    }

    if (global_illumination_fallback_pending_) {
        // The queued notice belongs to the screen that failed. A screen
        // change can reach advance before the next draw, so revalidate here
        // too: a new screen where global illumination works, or the palette
        // path, clears the stale notice before it can show.
        const auto palette_fallback = std::visit([](const auto& screen) { return screen.fallback_reason(); }, screen_);
        const auto gi_failure =
            std::visit([](const auto& screen) { return screen.global_illumination_fallback_reason(); }, screen_);
        if (palette_fallback || !gi_failure) {
            global_illumination_fallback_pending_ = false;
        }
    }

    if (global_illumination_fallback_pending_ && !toast_.shown()) {
        toast_.show(ui_,
                    {.heading = "Global illumination is off",
                     .name = {},
                     .reason = "The GPU couldn't set up radiance cascades, so the match uses its ordinary lighting. "
                               "Your setting is kept for later."});
        global_illumination_fallback_pending_ = false;
        global_illumination_fallback_shown_ = true;
    }

    const auto* playing = std::get_if<MatchScreen>(&screen_);
    match_mark_.follow(ui_, playing != nullptr && playing->match().backend() == game::DrawBackend::SDL, game_folder_);
    if (auto* match = std::get_if<MatchScreen>(&screen_)) {
        match->hold_zoom(game_input_.devices());
        match->scroll(game_input_.devices(), now_ms);
        match->advance(now_ms, game_input_.devices());
        follow_escape_menu(*match);
        follow_simultaneous_hud(match);
    } else if (auto* shown = std::get_if<MenuScreen>(&screen_)) {
        simultaneous_hud_.follow(ui_, {});
        shown->advance(now_ms);
        if (const auto sample = shown->take_sample_due()) {
            play_team_sample(*shown, *sample);
        }

        // The editor's sample stops as the editor closes, as one not played
        // yet is dropped.
        if (!shown->team_edit() && sound_.sample_playing()) {
            sound_.stop_sample();
        }
    } else {
        simultaneous_hud_.follow(ui_, {});
    }

    if (auto* staged = std::get_if<MenuScreen>(&screen_)) {
        staged->follow_stage(ui_);
    }
}

void RunningApp::play_team_sample(const MenuScreen& menu, game::TeamSample sample) {
    const auto& edit = menu.team_edit();
    if (!edit || !has_game_files(game_folder_)) {
        return;
    }

    const filesystem::GameFolder folder(game_folder_);
    const std::string_view sound = sample == game::TeamSample::VOICE ? "voice" : "fanfare";
    const auto wav = sample == game::TeamSample::VOICE ? game::voice_sample(folder, edit->team(), sdl::random_bits())
                                                       : game::fanfare_sample(folder, edit->team());
    if (!wav) {
        spdlog::info("the team's {} has no sample to play", sound);
        return;
    }

    if (sound_.play_sample(*wav)) {
        spdlog::info("plays a sample of the team's {}", sound);
    }
}

std::expected<void, std::string> RunningApp::draw() {
    // Nothing of a minimized window is on the screen to draw on, nor of one
    // that went as the app stopped.
    if (sdl::is_minimized(window_) || hidden_) {
        return {};
    }

    auto buffer = sdl::CommandBuffer::acquire(device_);
    if (!buffer) {
        return std::unexpected(buffer.error());
    }

    auto texture = buffer->acquire_swapchain_texture(swapchain_);
    if (!texture) {
        return std::unexpected(texture.error());
    }

    if (texture->texture == nullptr) {
        // No picture this frame, as while the window is hidden. The pages
        // still follow their values, so the keys find what they show.
        if (const auto size = sdl::pixel_size(window_)) {
            update_ui(*size);
        }

        return buffer->submit();
    }

    // While the menu closes in over the match left, the menu is drawn on
    // its picture, which goes over the match's on the screen.
    const sdl::SwapchainTexture target = exit_ ? exit_->menu_picture() : *texture;
    auto pass = sdl::begin_clear_pass(*buffer, target, CLEAR_COLOUR);
    if (!pass) {
        return std::unexpected(pass.error());
    }

    // The clear ends before the screen's world, the match or the menu's
    // sky, and the UI draw over it.
    pass->reset();
    const auto draw_world = [this, &buffer, &target](auto& screen) { return screen.draw(device_, *buffer, target); };
    if (auto drawn = std::visit(draw_world, screen_); !drawn) {
        return std::unexpected(std::move(drawn.error()));
    }

    const auto palette_fallback = std::visit([](const auto& screen) { return screen.fallback_reason(); }, screen_);
    if (palette_fallback) {
        // The palette path needs neither the cascades nor ordinary lighting,
        // so its notice and warning supersede any global illumination notice
        // for this picture without consuming the app's one GI warning.
        global_illumination_fallback_pending_ = false;
        if (!fallback_shown_ && !fallback_pending_) {
            spdlog::warn("using palette rendering for the GPU picture: {}", *palette_fallback);
            fallback_pending_ = true;
        }
    } else {
        const auto reason =
            std::visit([](const auto& screen) { return screen.global_illumination_fallback_reason(); }, screen_);
        if (reason) {
            if (!global_illumination_fallback_logged_) {
                spdlog::warn("using ordinary lighting for global illumination: {}", *reason);
                global_illumination_fallback_logged_ = true;
            }

            if (!global_illumination_fallback_shown_ && !global_illumination_fallback_pending_) {
                global_illumination_fallback_pending_ = true;
            }
        } else {
            // A queued notice belongs to the screen that failed; leaving it
            // for a picture where global illumination works cancels it.
            global_illumination_fallback_pending_ = false;
        }
    }

    if (entrance_) {
        if (auto drawn = entrance_->draw(buffer->get(), target, now_ms_); !drawn) {
            return std::unexpected(std::move(drawn.error()));
        }
    }

    update_ui({.width = static_cast<int>(target.width), .height = static_cast<int>(target.height)});
    ui_.draw(*buffer, target);
    if (exit_) {
        exit_->finish_menu_picture(buffer->get());
        if (auto drawn = exit_->draw(buffer->get(), *texture, now_ms_); !drawn) {
            return std::unexpected(std::move(drawn.error()));
        }
    }

    return buffer->submit();
}

std::optional<std::uint64_t> RunningApp::next_frame_ns(std::uint64_t now_ns) {
    // A stopped app draws nothing, so no refresh paces its frames.
    if (settings_.window.vsync && !hidden_) {
        return std::nullopt;
    }

    return frame_pace_.next_start_ns(now_ns, sdl::refresh_rate(window_));
}

void RunningApp::handle(const sdl::Quit& /*quit*/) {
    spdlog::info("quit requested");
    static_cast<void>(save_recording());
    keep_match_look();
    running_ = false;
}

void RunningApp::handle(const sdl::WindowCloseRequested& /*request*/) {
    spdlog::info("window close requested");
    static_cast<void>(save_recording());
    keep_match_look();
    running_ = false;
}

void RunningApp::handle(const sdl::WindowResized& resized) {
    spdlog::debug("window resized to {}x{}", resized.width, resized.height);
    // SDL sends a maximize, and the entry to fullscreen, before the resize it
    // causes, so neither's size replaces the one the window returns to.
    if (!settings_.window.maximized && !settings_.window.fullscreen) {
        settings_.window.width = resized.width;
        settings_.window.height = resized.height;
    }
}

void RunningApp::handle(const sdl::WindowMaximized& /*maximized*/) {
    spdlog::info("window maximized");
    settings_.window.maximized = true;
}

void RunningApp::handle(const sdl::WindowRestored& /*restored*/) {
    spdlog::info("window restored");
    // A maximized window going fullscreen is restored on the way, and
    // maximized again when it leaves: its maximize is kept for then.
    if (!settings_.window.fullscreen) {
        settings_.window.maximized = false;
    }
}

void RunningApp::handle(const sdl::WindowEnteredFullscreen& /*entered*/) {
    spdlog::info("window fullscreen");
    settings_.window.fullscreen = true;
    show_settings(ui_, shown_settings());
}

void RunningApp::handle(const sdl::WindowLeftFullscreen& /*left*/) {
    spdlog::info("window left fullscreen");
    settings_.window.fullscreen = false;
    show_settings(ui_, shown_settings());
}

void RunningApp::handle(const sdl::WindowFocusGained& /*gained*/) {
    in_front_ = true;
    sound_.set_focused(true);
}

void RunningApp::handle(const sdl::WindowFocusLost& /*lost*/) {
    in_front_ = false;
    sound_.set_focused(false);
}

void RunningApp::handle(const sdl::ScreensChanged& /*changed*/) {
    // The screen the window is on is where it opens the next run, as its
    // size is the size it opens at.
    const sdl::SavedScreen saved{.name = settings_.window.screen, .id = settings_.window.screen_id};
    if (sdl::SavedScreen on = sdl::window_screen(window_); !on.name.empty() && on != saved) {
        spdlog::info("window on screen {}", on.name);
        settings_.window.screen = std::move(on.name);
        settings_.window.screen_id = std::move(on.id);
    }

    show_screens_now();
}

// The interface hears each event first, and the game only what the interface
// didn't take. A key or a button let go always reaches the game too, so one
// pressed there doesn't stay down when the interface takes its release.

// While a Controls row asks for a key or a button, every press goes to it,
// the mouse's too, and none to the interface or the game; what is let go
// reaches them as ever, a screen row's lone modifier answering first.

void RunningApp::handle(const sdl::KeyChanged& changed) {
    if (control_question_.asked() && changed.down) {
        answer_control(game::GameInput::pressed(changed));
        return;
    }

    if (control_question_.asked()) {
        let_go_of_control(game::GameInput::released(changed));
    }

    // A text field with the focus has every key pressed there, not only the
    // ones the interface names, so typing never reaches the game.
    const bool typing = ui_.text_field_focused();
    const bool taken = to_interface(changed) || typing;
    if (!taken || !changed.down) {
        game_input_.apply(changed);
    }
}

void RunningApp::handle(const sdl::TextTyped& typed) {
    if (!to_interface(typed)) {
        game_input_.apply(typed);
    }
}

void RunningApp::handle(const sdl::MouseButtonChanged& changed) {
    if (control_question_.asked() && changed.down) {
        answer_control(game::GameInput::pressed(changed));
        return;
    }

    const bool taken = to_interface(changed);
    if (!taken || !changed.down) {
        game_input_.apply(changed);
    }
}

void RunningApp::handle(const sdl::MouseMoved& moved) {
    if (!to_interface(moved)) {
        game_input_.apply(moved);
    }
}

void RunningApp::handle(const sdl::MouseWheel& turned) {
    if (!to_interface(turned)) {
        game_input_.apply(turned);
    }
}

void RunningApp::handle(const sdl::MouseLeft& left) {
    to_interface(left);
    game_input_.apply(left);
}

void RunningApp::handle(const sdl::GamepadConnected& connected) {
    if (const auto pad = from_pad(connected)) {
        use_pad(*pad);
    }

    gamepad_to_interface(connected);
    game_input_.apply(connected);
}

void RunningApp::handle(const sdl::GamepadButtonChanged& changed) {
    if (control_question_.asked() && changed.down) {
        answer_control(game::GameInput::pressed(changed));
        return;
    }

    const bool taken = gamepad_to_interface(changed);
    if (!taken || !changed.down) {
        game_input_.apply(changed);
    }
}

// An axis has no release: while the interface takes the stick, the game has
// it at rest, so it never keeps one pushed from before.
void RunningApp::handle(const sdl::GamepadAxisMoved& moved) {
    const auto pressed = game::GameInput::pressed(moved);
    if (const auto axis = game::GameInput::axis_of(moved);
        axis && control_question_.holds(*axis, pressed.has_value())) {
        return;
    }

    if (control_question_.asked()) {
        answer_control(pressed);
        return;
    }

    if (gamepad_to_interface(moved)) {
        game_input_.apply(sdl::GamepadAxisMoved{.gamepad = moved.gamepad, .axis = moved.axis, .value = 0});
        return;
    }

    game_input_.apply(moved);
}

void RunningApp::handle(const sdl::FolderDialogAnswered& /*answered*/) {
    if (auto answer = folder_dialog_.take_answer()) {
        // The window has the keyboard back, or lost it to another program
        // while the dialog was open, where the music is silent.
        in_front_ = sdl::has_keyboard_focus(window_);
        sound_.set_focused(in_front_);
        sound_.set_dialog_open(false);
        std::visit([this](const auto& closed) { handle(closed); }, *answer);
    }
}

// From the General section a folder without the game's files is kept
// too, and the section says so. The Welcome page keeps only a folder with
// them: for another it says what the folder lacks (welcome_answer).
void RunningApp::handle(const sdl::FolderChosen& chosen) {
    if (!welcome_) {
        use_game_folder(chosen.folder);
        return;
    }

    const WelcomeAnswer answer = welcome_answer(*welcome_, chosen.folder);
    if (answer.leave) {
        use_game_folder(chosen.folder);
        leave_welcome();
        return;
    }

    spdlog::info("{} can't be the game folder", utils::utf8_text(chosen.folder));
    welcome_ = answer.shown;
    show_welcome(ui_, *welcome_);
}

void RunningApp::use_game_folder(const std::filesystem::path& folder) {
    spdlog::info("game folder {}", utils::utf8_text(folder));
    // The match's teams are the other folder's: its saved teams at their
    // places.
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (folder != game_folder_) {
        match_choices_.teams = game::MatchTeams();
        match_choices_.slots = game::TeamSlots();
        team_store_.reset();
        if (menu != nullptr) {
            menu->drop_teams();
        }
    }

    settings_.game.folder = folder;
    game_folder_ = folder;
    read_builtin_schemes();
    settings_changed_ = true;
    show_settings(ui_, shown_settings());
    sound_.load(game_folder_);
    // The Welcome page goes next, and the menu after it builds its own world
    // and stage.
    if (menu != nullptr && !welcome_) {
        menu->show_world(menu_world(game_folder_, settings_.window.backend, device_, swapchain_, window_));
        menu->show_stage(menu_stage(game_folder_, settings_.window.backend, device_, swapchain_), ui_);
    }
}

Settings RunningApp::shown_settings() const { return with_folder(settings_, game_folder_); }

void RunningApp::keep_menu_choices() {
    if (const auto* menu = std::get_if<MenuScreen>(&screen_)) {
        match_choices_ = menu->choices();
    }
}

void RunningApp::leave_welcome() {
    keep_menu_choices();
    auto menu = MenuScreen::create(ui_, {.folder = pages_folder_, .choices = match_choices_});
    if (!menu) {
        // Without its pages the app has nothing to show.
        failure_ = std::format("the menu doesn't show: {}", menu.error());
        running_ = false;
        return;
    }

    welcome_.reset();
    menu->show_world(menu_world(game_folder_, settings_.window.backend, device_, swapchain_, window_));
    menu->show_stage(menu_stage(game_folder_, settings_.window.backend, device_, swapchain_), ui_);
    screen_.emplace<MenuScreen>(std::move(*menu));
}

void RunningApp::handle(const sdl::DialogCancelled& /*cancelled*/) { spdlog::info("game folder kept"); }

void RunningApp::handle(const sdl::DialogFailed& failed) { spdlog::error("no folder dialog: {}", failed.error); }

void RunningApp::handle_ui_requests() {
    for (const ui::Sound sound : ui_.take_sounds()) {
        sound_.play(sound);
    }

    if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
        for (const ui::Sound sound : menu->take_sounds()) {
            sound_.play(sound);
        }
    }

    // The sound's sliders and its stepper, the interface's scale, V-sync, the
    // player's name, how a match is drawn and a row of the Replays page are
    // the app's to carry out, a row once for the event: a match shown is no
    // screen for what the menu was asked after it.
    const std::vector<std::string> actions = ui_.take_actions();
    bool replay_played = false;
    for (const std::string& action : actions) {
        if (const auto chosen = volume_chosen(action)) {
            set_volume(chosen->which, chosen->volume);
            continue;
        }

        if (const auto scale = ui_scale_chosen(action)) {
            set_ui_scale(*scale);
            continue;
        }

        if (auto name = name_typed(action)) {
            set_player_name(*std::move(name));
            continue;
        }

        if (const auto vsync = vsync_chosen(action)) {
            set_vsync(*vsync);
            continue;
        }

        if (const auto modern = modern_loading_chosen(action)) {
            set_modern_loading(*modern);
            continue;
        }

        if (const auto renderer = renderer_chosen(action)) {
            set_renderer(renderer->backend, renderer->gpu_driver);
            continue;
        }

        if (const auto screen = screen_chosen(action)) {
            set_screen(*screen);
            continue;
        }

        if (const auto heard = in_background_chosen(action)) {
            set_sound_in_background(*heard);
            continue;
        }

        if (const auto look = look_chosen(action, settings_.match)) {
            set_match_look(*look);
            continue;
        }

        if (const auto asked = control_asked(action)) {
            ask_control(*asked);
            continue;
        }

        if (controls_reset_pressed(action)) {
            set_bindings(controls::default_bindings());
            continue;
        }

        if (reset_pressed(action)) {
            const ResetStep step = reset_step_ == ResetStep::ASKED ? ResetStep::DONE : ResetStep::ASKED;
            if (step == ResetStep::DONE) {
                reset_settings();
            }

            set_reset_step(step);
            continue;
        }

        if (action == READ_GAMES_ACTION) {
            join_games_.read_again();
            continue;
        }

        if (const auto row = host_asked(action)) {
            host_at(*row);
            continue;
        }

        if (const auto row = join_asked(action)) {
            join_at(*row);
            continue;
        }

        if (const auto name = game_name_typed(action)) {
            host_game_.type_name(*name);
            continue;
        }

        if (const auto password = password_typed(action)) {
            host_game_.type_password(*password);
            continue;
        }

        if (const auto wormnat2 = wormnat2_chosen(action)) {
            set_wormnat2(*wormnat2);
            continue;
        }

        if (const auto wormhead_rules = host_rules_chosen(action)) {
            host_game_.choose_rules(*wormhead_rules, ui_);
            continue;
        }

        if (const auto password = password_action(action)) {
            if (password->typed) {
                joined_game_.type_password(*password->typed);
            }

            if (password->join) {
                joined_game_.give_password(ui_);
            }

            continue;
        }

        if (const auto line = line_typed(action)) {
            lobby_game().type_line(*line);
            continue;
        }

        if (const auto line = line_sent(action)) {
            lobby_game().say_line(*line, ui_);
            continue;
        }

        if (const auto step = lobby_team_step(action)) {
            if (const auto lit = change_team(host_game_, *step, ui_)) {
                ui_.refresh();
                if (!MenuScreen::focus(ui_, *lit)) {
                    spdlog::warn("the lobby's {} takes no focus", *lit);
                }
            }

            continue;
        }

        if (const auto step = lobby_scheme_step(action)) {
            if (!step->option) {
                step_lobby_scheme(step->way);
            } else {
                host_game_.step_quick_option(*step->option, step->way, ui_);
                if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
                    menu->follow_lobby_scheme(host_game_.scheme(), ui_);
                }
            }

            continue;
        }

        if (const auto slot = team_taken_back(action)) {
            joined_game_.take_back_team(*slot, ui_);
            continue;
        }

        // Add a team over the lobby brings the team chosen into it.
        if (auto* menu = std::get_if<MenuScreen>(&screen_);
            menu != nullptr && menu->page() == menu::MenuPage::ADD_TEAM && menu->holds_lobby()) {
            if (const auto place = saved_team_chosen(action)) {
                bring_team(*menu, *place);
                continue;
            }
        }

        if (action == READY_ACTION) {
            lobby_game().press_ready(ui_);
            continue;
        }

        if (action == START_ACTION) {
            host_game_.start(game_folder_, sdl::random_bits(), ui_);
            continue;
        }

        if (action == BACK_TO_LOBBY_ACTION) {
            host_game_.back_to_lobby(game_folder_, sdl::random_bits(), ui_);
            continue;
        }

        if (auto* menu = std::get_if<MenuScreen>(&screen_); menu != nullptr && action == CANCEL_OPEN_ACTION &&
                                                            menu->page() == menu::MenuPage::HOST_GAME &&
                                                            host_game_.opening()) {
            host_game_.cancel(ui_);
            menu->follow_opening_window(false, ui_);
            continue;
        }

        if (auto* menu = std::get_if<MenuScreen>(&screen_);
            menu != nullptr && action == OPEN_GAME_ACTION && menu->page() == menu::MenuPage::HOST_GAME) {
            if (host_game_.opening()) {
                continue;
            }

            const auto& builtins = game_builtins();
            if (!builtins) {
                spdlog::warn("the game isn't hosted: {}", unread_schemes_text(builtins.error()));
                toast_.show(
                    ui_,
                    {.heading = "This game isn't hosted", .name = {}, .reason = unread_schemes_text(builtins.error())});
                continue;
            }

            host_game_.open(settings_.player.name, game_folder_, *builtins, sdl::random_bits(), ui_);
            if (host_game_.opened()) {
                menu->follow_lobby_wormhead(host_game_.wormhead_lobby(), ui_);
                menu->follow_lobby_scheme(host_game_.scheme(), ui_);
                menu->open_hosted_lobby(ui_);
            } else if (host_game_.opening()) {
                menu->follow_opening_window(true, ui_);
            }

            continue;
        }

        if (const auto row = replay_chosen(action)) {
            if (!std::exchange(replay_played, true)) {
                play_replay(*row);
            }

            if (!std::holds_alternative<MenuScreen>(screen_)) {
                break;
            }

            continue;
        }

        carry_out(std::visit([this, &action](auto& screen) { return screen.apply_action(action, ui_); }, screen_));
    }

    follow_lit_row();
    if (!actions.empty()) {
        ui_.refresh();
    }
}

void RunningApp::carry_out(ScreenRequest request) {
    switch (request) {
    case ScreenRequest::NONE:
        return;
    case ScreenRequest::QUIT:
        spdlog::info("quit from the menu");
        running_ = false;
        return;
    case ScreenRequest::CHOOSE_GAME_FOLDER:
        // Its answer comes, an error too, so the music hears it close. On the
        // Welcome page it opens on the folder shown.
        folder_dialog_.open(window_, welcome_ && welcome_->folder ? *welcome_->folder : game_folder_);
        sound_.set_dialog_open(true);
        return;
    case ScreenRequest::ENTER_FULLSCREEN:
        if (const auto entered = sdl::set_window_mode(window_, sdl::WindowMode::FULLSCREEN); !entered) {
            spdlog::warn("the window can't go fullscreen: {}", entered.error());
        }

        return;
    case ScreenRequest::LEAVE_FULLSCREEN:
        if (const auto left = sdl::set_window_mode(window_, sdl::WindowMode::WINDOWED); !left) {
            spdlog::warn("the window can't leave fullscreen: {}", left.error());
        }

        return;
    case ScreenRequest::USE_FOUND_FOLDER:
        if (welcome_ && welcome_->folder && welcome_->check.usable()) {
            use_game_folder(*welcome_->folder);
            leave_welcome();
        }

        return;
    case ScreenRequest::LIST_SAVED_TEAMS:
        list_saved_teams();
        return;
    case ScreenRequest::SAVE_TEAM:
        save_team();
        return;
    case ScreenRequest::NEW_TEAM:
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            menu->edit_new_team(game::new_team(filesystem::GameFolder(game_folder_)), ui_);
        }
        return;
    case ScreenRequest::DELETE_TEAM:
        delete_team();
        return;
    case ScreenRequest::STEP_SCHEME:
        step_scheme();
        return;
    case ScreenRequest::SAVE_SCHEME:
        save_scheme();
        return;
    case ScreenRequest::DELETE_SCHEME:
        delete_scheme();
        return;
    case ScreenRequest::LIST_SAVED_MAPS:
        list_saved_maps();
        return;
    case ScreenRequest::LOAD_SAVED_MAP:
        load_saved_map();
        return;
    case ScreenRequest::LIST_IMPORT_PICTURES:
        list_import_pictures();
        return;
    case ScreenRequest::SAVE_MAP:
        save_map();
        return;
    case ScreenRequest::DELETE_SAVED_MAP:
        delete_saved_map();
        return;
    case ScreenRequest::NEW_MAP:
        if (auto* menu = std::get_if<MenuScreen>(&screen_); menu != nullptr && menu->page() == menu::MenuPage::LOBBY) {
            // Over the lobby, the map is the game hosted's, with the rolling
            // seed it leaves.
            const assets::RandomMap made = assets::random_map(sdl::random_bits(), christmas_today());
            host_game_.choose_own_map(game::MapFile{.thm = assets::write_generated_thm(made.header)}, made.rolling_seed,
                                      ui_);
        } else if (menu != nullptr) {
            menu->new_map(sdl::random_bits(), ui_);
            follow_map_pages();
        }

        return;
    case ScreenRequest::USE_LOBBY_MAP:
        if (const auto* menu = std::get_if<MenuScreen>(&screen_); menu != nullptr && menu->used_map()) {
            host_game_.choose_own_map(*menu->used_map(), std::nullopt, ui_);
        }

        return;
    case ScreenRequest::CHANGE_LOBBY_SCHEME:
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            host_game_.set_scheme(menu->lobby_scheme(), ui_);
            if (const auto notice = host_game_.take_scheme_notice()) {
                toast_.show(ui_, *notice);
            }

            menu->follow_lobby_scheme(host_game_.scheme(), ui_);
        }

        return;
    case ScreenRequest::PICK_LIBRARY_MAP:
        if (auto* menu = std::get_if<MenuScreen>(&screen_); menu != nullptr && menu->library_pick()) {
            // Over the lobby, the map chosen is the game hosted's.
            const bool over_lobby = menu->holds_lobby();
            const std::optional<std::string_view> wanted = menu->library_pick_seed_wanted();
            const auto chosen =
                menu->choose_library_map(wanted ? std::optional(library_map_seed(*wanted)) : std::nullopt, ui_);
            if (chosen && over_lobby) {
                host_game_.choose_library_map(*chosen, ui_);
            }

            follow_map_pages();
        }

        return;
    case ScreenRequest::START_MATCH:
        start_match();
        return;
    case ScreenRequest::REMOVE_PLAYER:
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            host_game_.remove_player(menu->take_player_removed(), ui_);
        }

        return;
    case ScreenRequest::RANDOM_NAMES:
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            std::array<std::uint32_t, assets::TEAM_WORM_COUNT> draws{};
            std::ranges::generate(draws, [] { return sdl::random_bits(); });
            menu->give_random_names(draws, ui_);
        }

        return;
    case ScreenRequest::ROLL_MAP:
        if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
            const std::uint32_t seed = sdl::random_bits();
            menu->roll_map(seed, sdl::random_bits(), ui_);
            follow_map_pages();
        }

        return;
    }
}

void RunningApp::list_saved_teams() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    // Without the game's folder, the working folder isn't read in its place.
    if (!has_game_files(game_folder_)) {
        const std::string why = "Choose Worms Armageddon's folder in Settings to see its teams.";
        spdlog::warn("no saved teams: {}", why);
        menu->list_saved_teams(std::unexpected(why), game::TeamSlots(), ui_);
        return;
    }

    // The game reads the file once.
    if (!team_store_) {
        auto read = game::TeamStore::read(game_folder_);
        if (!read) {
            spdlog::warn("no saved teams: {}", read.error());
            menu->list_saved_teams(std::unexpected(read.error()), game::TeamSlots(), ui_);
            return;
        }

        team_store_ = std::move(*read);
    }

    // WA.exe writes its default team file as it starts when there is none,
    // which WORMHEAD doesn't have: the file is looked for again next time.
    if (!team_store_->found()) {
        team_store_.reset();
        const std::string why =
            "Worms Armageddon makes its team file the first time it starts: start it once to save teams here.";
        spdlog::warn("no saved teams: {}", why);
        menu->list_saved_teams(std::unexpected(why), game::TeamSlots(), ui_);
        return;
    }

    if (!team_store_->can_save()) {
        spdlog::warn("the saved teams can't be edited: User\\Teams\\WG.WGT holds more than the game keeps");
    }

    const auto teams = team_store_->teams();
    menu->list_saved_teams(std::vector<assets::Team>(teams.begin(), teams.end()), team_store_->slots(), ui_,
                           team_store_->can_save());
}

template <typename Change>
std::expected<void, std::string> RunningApp::with_team_store(Change&& change) {
    if (!team_store_) {
        auto read = game::TeamStore::read(game_folder_);
        if (!read) {
            return std::unexpected(read.error());
        }

        team_store_ = std::move(*read);
    }

    return std::forward<Change>(change)(*team_store_);
}

void RunningApp::read_changed_teams() {
    if (!team_store_ || !team_store_->stale()) {
        return;
    }

    spdlog::info("User\\Teams\\WG.WGT is read again: the match's saved teams go");
    team_store_.reset();
    match_choices_.teams = game::MatchTeams();
    match_choices_.slots = game::TeamSlots();
    // The menu shows here only back from the Team editor, on Add a team or
    // Your teams, which lists the file as it is now. Refused statistics come
    // while the match screen shows, and the menu after it lists the file when
    // Add a team opens.
    if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
        menu->saved_teams_changed(ui_);
        if (menu->shows_saved_teams()) {
            list_saved_teams();
        }
    }
}

void RunningApp::step_scheme() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    // Without the game's built-ins there is nothing to step through.
    const auto& builtins = game_builtins();
    if (!builtins) {
        spdlog::warn("the scheme isn't stepped: {}", unread_schemes_text(builtins.error()));
        return;
    }

    const std::vector<game::UserScheme> files = game::read_user_schemes(game_folder_);
    tell_passed_schemes(files, menu->step_scheme(*builtins, files, ui_));
}

void RunningApp::step_lobby_scheme(match_setup::StepWay way) {
    // Without the game's built-ins there is nothing to step through.
    const auto& builtins = game_builtins();
    if (!builtins) {
        spdlog::warn("the scheme isn't stepped: {}", unread_schemes_text(builtins.error()));
        return;
    }

    const std::vector<game::UserScheme> files = game::read_user_schemes(game_folder_);
    tell_passed_schemes(files, host_game_.step_scheme(*builtins, way, files, ui_));
    if (const auto notice = host_game_.take_scheme_notice()) {
        toast_.show(ui_, *notice);
    }

    if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
        menu->follow_lobby_scheme(host_game_.scheme(), ui_);
    }
}

void RunningApp::tell_passed_schemes(std::span<const game::UserScheme> files, std::span<const std::string> passed) {
    // A toast for each file passed over, the last one staying.
    for (const std::string& name : passed) {
        const auto file = std::ranges::find(files, name, &game::UserScheme::file);
        const std::string reason = file->scheme.error_or(std::string());
        spdlog::warn("the scheme {} is passed over: {}", name, reason);
        toast_.show(ui_, {.heading = "This scheme can't be used",
                          .name = filesystem::utf8_file_name(name).value_or(name),
                          .reason = sentence(reason)});
    }
}

const std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure>& RunningApp::game_builtins() {
    if (builtins_folder_ != game_folder_) {
        builtins_folder_ = game_folder_;
        builtins_ = read_game_builtins(game_folder_);
    }

    return builtins_;
}

void RunningApp::read_builtin_schemes() {
    const auto& builtins = game_builtins();
    // The General section says why a folder's built-ins don't read, unless
    // it says the game's files aren't there at all.
    show_unread_schemes(ui_, builtins || game_folder_.empty() ? std::string() : unread_schemes_text(builtins.error()));
    if (!builtins) {
        return;
    }

    match_choices_.scheme.read_builtin(*builtins);
    if (auto* menu = std::get_if<MenuScreen>(&screen_)) {
        menu->read_builtin_scheme(*builtins, ui_);
    }
}

void RunningApp::save_scheme() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->scheme_save()) {
        return;
    }

    const SchemeSave save = *menu->scheme_save();
    // The name is the file's, in the system's narrow encoding.
    const std::string shown = filesystem::utf8_file_name(save.name).value_or(save.name);
    if (!has_game_files(game_folder_)) {
        spdlog::warn("the scheme {} isn't saved: choose Worms Armageddon's folder in Settings", shown);
        toast_.show(ui_, {.heading = "This scheme isn't saved",
                          .name = shown,
                          .reason = "Choose Worms Armageddon's folder in Settings to save schemes."});
        return;
    }

    if (!save.over && game::has_user_scheme(game_folder_, save.name)) {
        menu->ask_save_over(ui_);
        return;
    }

    const auto saved = game::save_user_scheme(game_folder_, save.name, menu->choices().scheme);
    if (!saved && !saved.error().rules_only) {
        spdlog::warn("the scheme {} isn't saved: {}", shown, saved.error().reason);
        toast_.show(ui_,
                    {.heading = "This scheme isn't saved", .name = shown, .reason = sentence(saved.error().reason)});
        return;
    }

    if (saved) {
        spdlog::info("saved the scheme {}", shown);
    } else {
        // The scheme's own file is written, so the scheme is saved: only the
        // file of its WORMHEAD rules is as it was.
        spdlog::warn("the scheme {} is saved, its WORMHEAD rules aren't: {}", shown, saved.error().reason);
        toast_.show(ui_, {.heading = "This scheme's WORMHEAD rules aren't saved",
                          .name = shown,
                          .reason = sentence(saved.error().reason)});
    }

    menu->scheme_saved(ui_);
}

void RunningApp::delete_scheme() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->choices().scheme.file()) {
        return;
    }

    const std::string file = *menu->choices().scheme.file();
    const std::string name = filesystem::utf8_file_name(file).value_or(file);
    const auto deleted = game::delete_user_scheme(game_folder_, file);
    // The scheme is gone once its own file is, also where the file of its
    // WORMHEAD rules stays behind.
    const bool gone = deleted.has_value() || deleted.error().rules_only;
    if (deleted) {
        spdlog::info("deleted the scheme {}", name);
    } else if (gone) {
        spdlog::warn("the scheme {} is deleted, its WORMHEAD rules aren't: {}", name, deleted.error().reason);
        toast_.show(ui_, {.heading = "This scheme's WORMHEAD rules aren't deleted",
                          .name = name,
                          .reason = sentence(deleted.error().reason)});
    } else {
        spdlog::warn("the scheme {} isn't deleted: {}", name, deleted.error().reason);
        toast_.show(ui_,
                    {.heading = "This scheme isn't deleted", .name = name, .reason = sentence(deleted.error().reason)});
    }

    menu->scheme_deleted(gone, ui_);
}

void RunningApp::list_saved_maps() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    // Without the game's folder there is no SavedLevels to list.
    if (!has_game_files(game_folder_)) {
        spdlog::warn("no saved maps listed: choose Worms Armageddon's folder in Settings");
        toast_.show(ui_, {.heading = "No saved maps",
                          .name = {},
                          .reason = "Choose Worms Armageddon's folder in Settings to load maps."});
        menu->show_saved_maps({}, ui_);
        return;
    }

    menu->show_saved_maps(game::saved_maps(game_folder_, menu->map_files().folder()), ui_);
}

void RunningApp::list_import_pictures() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    // Without the game's folder there is no User\Import to list.
    if (!has_game_files(game_folder_)) {
        spdlog::warn("no pictures listed: choose Worms Armageddon's folder in Settings");
        toast_.show(ui_, {.heading = "No pictures",
                          .name = {},
                          .reason = "Choose Worms Armageddon's folder in Settings to import pictures."});
        menu->show_import_pictures({}, ui_);
        return;
    }

    menu->show_import_pictures(game::import_pictures(game_folder_), ui_);
}

void RunningApp::do_import_work() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    switch (menu->map_files().work()) {
    case MapFilesWindow::Work::NONE:
        return;
    case MapFilesWindow::Work::READ:
        read_import_picture();
        return;
    case MapFilesWindow::Work::CUT:
        menu->cut_import_picture(ui_);
        return;
    }
}

void RunningApp::read_import_picture() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    if (!menu->map_edit()) {
        menu->import_picture_unread(ui_);
        return;
    }

    const std::string& file = menu->map_files().file();
    const std::string name = filesystem::utf8_file_name(file).value_or(file);
    auto picture = game::read_import_picture(game_folder_, file);
    // WA.exe's Import says nothing of a picture it can't read; the toast
    // says why.
    if (!picture) {
        menu->import_picture_unread(ui_);
        spdlog::warn("the picture {} isn't imported: {}", name, picture.error());
        toast_.show(ui_, {.heading = "This picture isn't imported", .name = name, .reason = sentence(picture.error())});
        return;
    }

    spdlog::info("imported the picture {}", name);
    menu->import_picture_read(std::move(*picture), ui_);
}

void RunningApp::load_saved_map() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->map_edit()) {
        return;
    }

    const MapFilesWindow& files = menu->map_files();
    const std::string name = filesystem::utf8_file_name(files.file()).value_or(files.file());
    auto loaded = game::load_saved_map(game_folder_, files.folder(), files.file(), *menu->map_edit());
    if (!loaded) {
        spdlog::warn("the map {} isn't loaded: {}", name, loaded.error());
        toast_.show(ui_, {.heading = "This map isn't loaded", .name = name, .reason = sentence(loaded.error())});
        return;
    }

    spdlog::info("loaded the map {}", name);
    // WA.exe's editor shows each of libpng's warnings in a box; the toast
    // shows the first, and the log has them all.
    for (const std::string& warning : loaded->warnings) {
        spdlog::warn("the map {}: {}", name, warning);
    }
    if (!loaded->warnings.empty()) {
        toast_.show(ui_,
                    {.heading = "This map has a fault", .name = name, .reason = sentence(loaded->warnings.front())});
    }
    menu->saved_map_loaded(std::move(loaded->map), ui_);
}

void RunningApp::save_map() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->map_edit()) {
        return;
    }

    const MapFilesWindow& files = menu->map_files();
    // The name is the file's, in the system's narrow encoding.
    const std::string shown = filesystem::utf8_file_name(files.file()).value_or(files.file());
    if (!has_game_files(game_folder_)) {
        spdlog::warn("the map {} isn't saved: choose Worms Armageddon's folder in Settings", shown);
        toast_.show(ui_, {.heading = "This map isn't saved",
                          .name = shown,
                          .reason = "Choose Worms Armageddon's folder in Settings to save maps."});
        return;
    }

    const game::MapEdit& map = *menu->map_edit();
    if (!files.asks_over() && game::has_saved_map(game_folder_, files.file(), map)) {
        menu->ask_save_map_over(ui_);
        return;
    }

    if (const auto saved = game::save_map(game_folder_, files.file(), map); !saved) {
        spdlog::warn("the map {} isn't saved: {}", shown, saved.error());
        toast_.show(ui_, {.heading = "This map isn't saved", .name = shown, .reason = sentence(saved.error())});
        return;
    }

    spdlog::info("saved the map {}", shown);
    menu->map_saved(ui_);
}

void RunningApp::delete_saved_map() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr) {
        return;
    }

    const MapFilesWindow& files = menu->map_files();
    const std::string name = filesystem::utf8_file_name(files.file()).value_or(files.file());
    if (const auto deleted = game::delete_saved_map(game_folder_, files.folder(), files.file()); !deleted) {
        spdlog::warn("the map {} isn't deleted: {}", name, deleted.error());
        toast_.show(ui_, {.heading = "This map isn't deleted", .name = name, .reason = sentence(deleted.error())});
    } else {
        spdlog::info("deleted the map {}", name);
    }

    menu->saved_map_deleted(ui_);
    list_saved_maps();
}

void RunningApp::save_team() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->team_edit()) {
        return;
    }

    const game::TeamEdit& edit = *menu->team_edit();
    const std::string name = edit.name(0);
    // As the game's editor saves, it reads the team's pictures again.
    const assets::Team team = game::committed_team(filesystem::GameFolder(game_folder_), edit);
    const auto saved = with_team_store([&edit, &team](game::TeamStore& store) {
        return edit.is_new() ? store.add(team) : store.save(edit.place(), team);
    });
    if (!saved) {
        spdlog::warn("the team {} isn't saved: {}", name, saved.error());
        toast_.show(ui_, {.heading = "This team isn't saved", .name = name, .reason = sentence(saved.error())});
        read_changed_teams();
        return;
    }

    spdlog::info("saved the team {}", name);
    const game::TeamStore& store = team_store_.value();
    menu->team_saved(store.teams(), store.slots(), ui_);
}

void RunningApp::delete_team() {
    auto* menu = std::get_if<MenuScreen>(&screen_);
    if (menu == nullptr || !menu->team_edit() || menu->team_edit()->is_new()) {
        return;
    }

    const game::TeamEdit& edit = *menu->team_edit();
    const std::string name = edit.saved_name();
    if (const auto deleted = with_team_store([&edit](game::TeamStore& store) { return store.remove(edit.place()); });
        !deleted) {
        spdlog::warn("the team {} isn't deleted: {}", name, deleted.error());
        toast_.show(ui_, {.heading = "This team isn't deleted", .name = name, .reason = sentence(deleted.error())});
        menu->team_kept(ui_);
        read_changed_teams();
        return;
    }

    spdlog::info("deleted the team {}", name);
    const game::TeamStore& store = team_store_.value();
    menu->team_deleted(store.teams(), store.slots(), ui_);
}

void RunningApp::bring_team(MenuScreen& menu, std::size_t place) {
    const std::vector<assets::Team>& saved = menu.saved_teams();
    if (place >= saved.size()) {
        return;
    }

    // A team brought into a game joined shows once its host takes it, and the
    // lobby lights its place meanwhile. The lobby names the team by its store
    // slot, as the game's does.
    const auto slot = static_cast<std::size_t>(menu.choices().slots.slot(place));
    menu.team_brought(lobby_game().bring_team(slot, saved[place], ui_), ui_);
}

void RunningApp::set_volume(Settings::Sound::Volume which, int volume) {
    volume = Settings::Sound::held(volume);
    int& kept = settings_.sound.volume(which);
    if (volume == kept) {
        return;
    }

    spdlog::debug("sound: {} volume {}", Settings::Sound::name(which), volume);
    kept = volume;
    held_change_ = true;
    hear_sound_settings(sound_, settings_.sound);
    show_settings(ui_, shown_settings());
}

void RunningApp::update_ui(const sdl::PixelSize& size) {
    ui_.update(size);
    if (const float scale = ui_.scale(); scale != shown_ui_scale_) {
        shown_ui_scale_ = scale;
        show_ui_scale_now(ui_);
    }
}

void RunningApp::set_ui_scale(Settings::UI::Scale scale) {
    spdlog::info("interface scale {}", Settings::UI::name(scale));
    settings_.ui.scale = scale;
    settings_changed_ = true;
    ui_.set_scale(Settings::UI::pixels_a_dp(scale));
    show_settings(ui_, shown_settings());
}

void RunningApp::set_player_name(std::string&& name) {
    if (name == settings_.player.name) {
        return;
    }

    settings_.player.name = std::move(name);
    held_change_ = true;
    join_games_.set_name(settings_.player.name);
    show_settings(ui_, shown_settings());
}

void RunningApp::set_vsync(bool vsync) {
    // A GPU that can't change it keeps it as it is, and so does the stepper.
    if (const auto set = sdl::set_vsync(swapchain_, vsync); !set) {
        spdlog::warn("vsync stays {}: {}", vsync ? "off" : "on", set.error());
        toast_.show(ui_, {.heading = "This setting stays as it is", .name = "V-sync", .reason = sentence(set.error())});
        return;
    }

    spdlog::info("vsync {}", vsync ? "on" : "off");
    settings_.window.vsync = vsync;
    settings_changed_ = true;
    show_settings(ui_, shown_settings());
}

void RunningApp::set_modern_loading(bool modern) {
    spdlog::info("matches load {}", modern ? "in the modern way" : "on WA's loading screen");
    settings_.window.modern_loading = modern;
    make_lens_early();
    settings_changed_ = true;
    show_settings(ui_, shown_settings());
}

void RunningApp::set_screen(const std::string& name) {
    const auto moved = sdl::move_to_screen(window_, name);
    if (!moved) {
        spdlog::warn("the window stays where it is: {}", moved.error());
        toast_.show(ui_, {.heading = "The window stays where it is", .name = name, .reason = sentence(moved.error())});
        return;
    }

    spdlog::info("window moved to screen {}", name);
    settings_.window.screen = moved->name;
    settings_.window.screen_id = moved->id;
    settings_changed_ = true;
    show_screens_now();
}

void RunningApp::set_renderer(game::DrawBackend backend, const std::string& gpu_driver) {
    if (backend != settings_.window.backend) {
        // A screen that can't switch stays drawn as it was, and so does the
        // setting.
        if (!std::visit([this, backend](auto& screen) { return screen.set_backend(device_, backend); }, screen_)) {
            return;
        }

        spdlog::info("the worlds drawn by {}", backend == game::DrawBackend::CPU ? "the CPU" : "SDL");
        settings_.window.backend = backend;
        make_lens_early();
    }

    // The CPU keeps the driver the menus run on.
    if (backend == game::DrawBackend::SDL && gpu_driver != settings_.window.gpu_driver) {
        spdlog::info("GPU driver {} from the next run", gpu_driver);
        settings_.window.gpu_driver = gpu_driver;
    }

    settings_changed_ = true;
    show_settings(ui_, shown_settings());
    show_renderers_now();
}

void RunningApp::show_renderers_now() { show_renderers(ui_, gpu_drivers_, gpu_driver_, settings_.window); }

void RunningApp::show_screens_now() {
    const std::string on = sdl::window_screen(window_).name;
    show_screens(ui_, sdl::screen_names(), on.empty() ? settings_.window.screen : on);
}

void RunningApp::set_sound_in_background(bool heard) {
    spdlog::info("sound in background {}", heard ? "on" : "off");
    settings_.sound.in_background = heard;
    settings_changed_ = true;
    sound_.set_heard_in_background(heard);
    show_settings(ui_, shown_settings());
}

void RunningApp::set_wormnat2(bool wormnat2) {
    spdlog::info("games in WormNET rooms hosted {}", wormnat2 ? "through WormNAT2" : "directly");
    settings_.hosting.wormnat2 = wormnat2;
    settings_changed_ = true;
    host_game_.choose_wormnat2(wormnat2, ui_);
}

void RunningApp::set_match_look(const game::MatchLook& look) {
    spdlog::info(
        "match detail {}, see-through tags {}, replay info {}, drop shadow {}, lighting {}, particles {}, "
        "bloom {}",
        look.detail, look.see_through_tags ? "on" : "off", look.replay_info ? "on" : "off",
        look.drop_shadow ? "on" : "off", game::lighting_name(look.lighting), look.particles ? "on" : "off",
        look.bloom ? "on" : "off");
    settings_.match = look;
    settings_changed_ = true;
    show_settings(ui_, shown_settings());
}

void RunningApp::reset_settings() {
    spdlog::info("settings reset");
    const Settings fresh = settings_.reset();
    if (settings_.window.fullscreen) {
        carry_out(ScreenRequest::LEAVE_FULLSCREEN);
    }

    if (fresh.window.vsync != settings_.window.vsync) {
        set_vsync(fresh.window.vsync);
    }

    set_ui_scale(fresh.ui.scale);
    for (const Settings::Sound::Volume which : Settings::Sound::VOLUMES) {
        set_volume(which, fresh.sound.volume(which));
    }

    set_sound_in_background(fresh.sound.in_background);
    set_match_look(fresh.match);
    set_bindings(fresh.controls.bindings);
    set_renderer(fresh.window.backend, fresh.window.gpu_driver);
}

void RunningApp::set_reset_step(ResetStep step) {
    if (step != reset_step_) {
        reset_step_ = step;
        show_reset_step(ui_, step);
    }
}

void RunningApp::ask_control(ControlAsked asked) {
    control_question_.ask(asked);
    ui_input_.stop_repeat();
    show_controls(ui_, settings_.controls.bindings, control_question_.asked());
}

void RunningApp::answer_control(std::optional<controls::Control> pressed) {
    controls::BindingSet bindings = settings_.controls.bindings;
    follow_answer(control_question_.answer(pressed, bindings), bindings);
}

void RunningApp::let_go_of_control(std::optional<controls::Control> released) {
    controls::BindingSet bindings = settings_.controls.bindings;
    follow_answer(control_question_.let_go(released, bindings), bindings);
}

void RunningApp::follow_answer(ControlAnswer answer, const controls::BindingSet& bindings) {
    switch (answer) {
    case ControlAnswer::NONE:
        return;
    case ControlAnswer::REFUSED:
        sound_.play(ui::Sound::REFUSED);
        return;
    case ControlAnswer::CANCELLED:
        sound_.play(ui::Sound::NO);
        show_controls(ui_, settings_.controls.bindings, std::nullopt);
        return;
    case ControlAnswer::BOUND:
        sound_.play(ui::Sound::YES);
        set_bindings(bindings);
        return;
    }
}

void RunningApp::set_bindings(const controls::BindingSet& bindings) {
    control_question_.cancel();
    if (bindings != settings_.controls.bindings) {
        spdlog::info("controls changed");
        settings_.controls.bindings = bindings;
        settings_changed_ = true;
    }

    show_controls(ui_, settings_.controls.bindings, std::nullopt);
}

void RunningApp::use_pad(bool pad) {
    if (pad != pad_used_) {
        pad_used_ = pad;
        show_hints(ui_, pad_used_);
    }
}

template <typename Happened>
bool RunningApp::to_interface(const Happened& happened) {
    bool taken = false;
    for (const ui::Event& event : ui_input_.apply(happened)) {
        if (const auto pad = from_pad(event)) {
            use_pad(*pad);
        }

        // The screen hears its own keys and buttons before the pages.
        const bool used =
            std::visit([this, &event](auto& screen) { return screen.apply_input(event, ui_); }, screen_) ||
            ui_.apply(event);
        taken = used || taken;
    }

    return taken || ui_.holds_input();
}

template <typename Happened>
bool RunningApp::gamepad_to_interface(const Happened& happened) {
    const bool taken = to_interface(happened);
    if (!ui_.holds_input()) {
        ui_input_.stop_repeat();
    }

    return taken;
}

void RunningApp::repeat_gamepad() {
    if (!ui_.holds_input()) {
        ui_input_.stop_repeat();
        return;
    }

    // A repeat is the interface's alone: the game had the press.
    if (const auto repeat = ui_input_.repeat(sdl::ticks())) {
        std::ignore = ui_.apply(*repeat);
    }
}

}  // namespace wh::app
