// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <app_sound.hh>
#include <controls/control_question.hh>
#include <frame_pace.hh>
#include <match/match_maps.hh>
#include <match/match_rounds.hh>
#include <match/offline_match.hh>
#include <match/replay_maps.hh>
#include <match/shopper_maps.hh>
#include <online/host_game.hh>
#include <online/join_games.hh>
#include <online/joined_game.hh>
#include <online/lobby_game.hh>
#include <online/online_match.hh>
#include <overlays/fallback_notices.hh>
#include <overlays/match_mark.hh>
#include <overlays/round_words.hh>
#include <overlays/shown_page.hh>
#include <overlays/toast.hh>
#include <pages/reset_step.hh>
#include <pages/welcome_shown.hh>
#include <screens/loading_screen.hh>
#include <screens/match_exit.hh>
#include <screens/match_screen.hh>
#include <screens/menu_screen.hh>
#include <screens/porthole.hh>
#include <screens/screen.hh>
#include <screens/screen_request.hh>

#include <wh/app/app.hh>
#include <wh/app/settings.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/events/control.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/game_input.hh>
#include <wh/game/match/match.hh>
#include <wh/game/match/match_loading.hh>
#include <wh/game/match/match_look.hh>
#include <wh/game/match/match_statistics.hh>
#include <wh/game/replays/replay_facts.hh>
#include <wh/game/replays/replay_list.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/rounds/played_round.hh>
#include <wh/game/rounds/recording_name.hh>
#include <wh/game/teams/team_icons.hh>
#include <wh/game/teams/team_samples.hh>
#include <wh/game/teams/team_store.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/gpu/lens.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/files/folder_dialog.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/sdl/input/events.hh>
#include <wh/sdl/input/gamepads.hh>
#include <wh/sdl/window/video.hh>
#include <wh/sdl/window/window.hh>
#include <wh/ui/ui_input.hh>
#include <wh/update/update_check.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// What a match loading is for: the recording of the Replays page's row
// `replay_row`, a round of the offline match, its second or a later one
// when `next_round`, or the round the lobby handed over when `online_round`.
struct LoadingFor {
    std::optional<std::size_t> replay_row;
    bool next_round = false;
    bool online_round = false;
};

// The app as it runs: its window, its screen and pages, its sound, and the
// games the player hosts or joins. App holds it, so that app.hh names none
// of these.
class RunningApp {
    // The tests choose a folder as the folder dialog would.
    friend struct test::AppAccess;

public:
    // On the menu, or on the options' match's screen when there is one; on
    // a first run, on the Welcome page.
    [[nodiscard]] static std::expected<RunningApp, std::string> create(AppOptions&& options);

    RunningApp(RunningApp&&) noexcept = default;
    // Assigning member by member would destroy the old window before its swapchain.
    RunningApp& operator=(RunningApp&&) = delete;
    ~RunningApp() = default;

    // False once a quit or a window close request is handled, or once the
    // app has nothing to show, and the game the player hosted is off
    // WormNET's list: a game hosted closes as the app stops, and the app's
    // frames go on until WormNET was told, as a game joined is left and
    // its host told.
    [[nodiscard]] bool running() const { return running_ || serves_players(); }

    // Why the app stopped, when it stopped for want of something to show.
    [[nodiscard]] const std::optional<std::string>& failure() const { return failure_; }

    void handle_events();
    // The screen's time: a match's engine frames due by `now_ms`, the app's
    // milliseconds; a toast's; the WormNET page's reads of its games; and
    // the game the player hosts.
    void advance(std::uint64_t now_ms);
    [[nodiscard]] std::expected<void, std::string> draw();
    // When the frame after the one drawn by `now_ns`, the app's nanoseconds,
    // is to start: none while frames wait for the screen's refresh. With
    // V-sync off the menu's frames and a match's come at the screen's refresh
    // rate, as it shows no more, and so do a stopped app's, which draws none.
    [[nodiscard]] std::optional<std::uint64_t> next_frame_ns(std::uint64_t now_ns);

    [[nodiscard]] const Screen& screen() const { return screen_; }

    // Kept up with the window's size and state, to save for the next run.
    [[nodiscard]] const Settings& settings() const { return settings_; }

    // Whether a page changed the settings since the last call, so they're
    // saved then and not only at exit. A slider's moves and a name's keys
    // count once they have stood still for App::SAVE_DELAY_MS: a drag, a key
    // held down or a name typed changes them many times a second, and the
    // file is written once for them.
    [[nodiscard]] bool take_settings_changed();

    // The notice over the pages.
    [[nodiscard]] const Toast& toast() const { return toast_; }

    // What the General section's Reset all settings button shows.
    [[nodiscard]] ResetStep reset_step() const { return reset_step_; }

    // What the game hears: what the interface didn't take.
    [[nodiscard]] const game::GameInput& game_input() const { return game_input_; }

private:
    RunningApp(sdl::Video&& video, sdl::Gamepads&& gamepads, sdl::Window&& window, sdl::GpuDevice&& device,
               sdl::Swapchain&& swapchain, rmlui::UI&& ui, Screen&& screen, const Settings& settings,
               const std::filesystem::path& game_folder, const std::filesystem::path& pages_folder, AppSound&& sound,
               wormnet::GameListOptions&& wormnet_options, HostingOptions&& hosting);

    // Whether a game hosted or joined holds connections to its players,
    // which the app answers whatever its window does.
    [[nodiscard]] bool serves_players() const { return host_game_.hosting() || joined_game_.connected(); }

    // Whether a minimized window wakes an engine frame on, rather than
    // waiting for an event: a match, a match loading, or players to serve.
    [[nodiscard]] bool wakes_minimized() const;

    void handle(const sdl::Quit& quit);
    void handle(const sdl::WindowCloseRequested& request);
    void handle(const sdl::WindowResized& resized);
    void handle(const sdl::WindowMaximized& maximized);
    void handle(const sdl::WindowRestored& restored);
    void handle(const sdl::WindowEnteredFullscreen& entered);
    void handle(const sdl::WindowLeftFullscreen& left);
    void handle(const sdl::WindowFocusGained& gained);
    void handle(const sdl::WindowFocusLost& lost);
    void handle(const sdl::ScreensChanged& changed);
    void handle(const sdl::KeyChanged& changed);
    void handle(const sdl::TextTyped& typed);
    void handle(const sdl::MouseButtonChanged& changed);
    void handle(const sdl::MouseMoved& moved);
    void handle(const sdl::MouseWheel& turned);
    void handle(const sdl::MouseLeft& left);
    void handle(const sdl::GamepadConnected& connected);
    void handle(const sdl::GamepadButtonChanged& changed);
    void handle(const sdl::GamepadAxisMoved& moved);
    void handle(const sdl::FolderDialogAnswered& answered);
    void handle(const sdl::FolderChosen& chosen);
    void handle(const sdl::DialogCancelled& cancelled);
    void handle(const sdl::DialogFailed& failed);

    // What the last event made the interface ask for: the sounds of the
    // pages and of the menu's own keys played, and the pages' actions
    // carried out by the screen shown, or by the app. The pages an action
    // changed are brought up to date at once, so the next event meets them
    // as it left them, even within one frame.
    void handle_ui_requests();
    // What a screen asked of the app.
    void carry_out(ScreenRequest request);
    // The Replays page lists the game folder's recordings each time it opens,
    // with the focus back on the row last played, when it has that row.
    void follow_replays_page();
    // Match setup shows the match's map, built from the game folder's
    // themes, with a seed rolled for it the first time; the Map editor shows
    // its own. Each map changed is built, and shown once it is: the picture
    // before it stays until then.
    void follow_map_pages();
    // The Shopper map the Map editor waits for is made while the frames go
    // on, and given to it once it is.
    void follow_shopper_map();
    // The Replays page's card tells about the row the focus lit, and Match
    // setup shows the window of the control it lit, however it got there.
    void follow_lit_row();
    // The Team editor's pictures show its team's special weapon and grave,
    // read from the game folder as the editor opens and as they change.
    void follow_team_editor();
    // The scheme's Weapons page shows WA.exe's weapon icons, read from the
    // game folder the first time it opens on that folder.
    void follow_weapons_page();
    // A match this machine plays waits while the window is minimized, and
    // holds the mouse while it has the cursor, as WA's does: the cursor
    // hidden, and the mouse's moves panning on past the screen's edges. The
    // window takes typed text while the match's chat line is open.
    void follow_match_window();
    // What the match's Escape menu asked of the app this frame.
    void follow_escape_menu(MatchScreen& match);
    // Tells the player, once each, what happened in a simultaneous online
    // round: the players who left it or parted from it, and a turn lost.
    void follow_round_notices(MatchScreen& match);
    // A sample of the voice or fanfare the Team editor's team has now, read
    // from the game's folder (game::voice_sample, game::fanfare_sample).
    void play_team_sample(const MenuScreen& menu, game::TeamSample sample);
    // The recording of the Replays page's row `row` plays on a match's
    // screen; one that doesn't load stays on the page, and a toast says why.
    void play_replay(std::size_t row);
    // A head on the WormNET page, the list's row `row`, was pressed: Host a
    // game opens for its room, or for the local network.
    void host_at(std::size_t row);
    // The seed WA's map list picks for the library's map `name` as it is
    // chosen (match_setup::named_map_seed), from the machine's random bits.
    [[nodiscard]] std::uint32_t library_map_seed(std::string_view name) const;
    // The Map library's row at `place` is lit: its map, with a seed of its
    // own, shows on the card.
    void light_library_map(std::size_t place);
    // A game on the WormNET page, the list's row `row`, was pressed, or JOIN
    // GAME with it lit: the player joins it, and its lobby shows.
    void join_at(std::size_t row);
    // The match Match setup chose starts on a match's screen, its teams
    // played on this machine, or between its rounds its next round; one that
    // doesn't start stays on the page, and a toast says why.
    void start_match();
    // `set_up` loads on the loading screen, from the menu shown, for
    // `loading_for`.
    void load_match(game::MatchLoading::SetUp&& set_up, const LoadingFor& loading_for);
    // `loading` on the loading screen, in the place of `menu`, for a screen
    // of `size`: in the modern way where the player has it, the SDL backend
    // draws and the lens is there, the menu going on live until the match is
    // loaded and opens out of it.
    void show_loading(MenuScreen&& menu, game::MatchLoading&& loading, const sdl::PixelSize& size);
    // Whether a match would come in and go out in the modern way: the
    // player's choice, and only where the SDL backend draws.
    [[nodiscard]] bool modern_loading() const;
    // The lens of the ways into a match and out of it, made the first time
    // it is wanted and kept, as the GPU takes a while to make it; none, said
    // once, where the GPU can't.
    [[nodiscard]] const gpu::Lens* lens();
    // The lens made now where a match would come in the modern way, so that
    // START doesn't wait for it.
    void make_lens_early();
    // The menu of `loading`, the modern way's, as it shows now, on a picture
    // that opens over the match; none, with a warning, where the GPU can't
    // keep or draw it.
    [[nodiscard]] std::optional<Porthole> match_entrance(LoadingScreen& loading);
    // `loading`'s menu as it shows now drawn on `entrance`'s picture, its
    // world and its pages.
    [[nodiscard]] std::expected<void, std::string> draw_menu(LoadingScreen& loading, const Porthole& entrance);
    // The match `left` as it shows now, in the modern way, on a picture the
    // menu that takes its place closes in over; none where the match goes as
    // in WA, and none, with a warning, where the GPU can't keep or draw it.
    [[nodiscard]] std::optional<MatchExit> match_exit(MatchScreen& left);
    // `left` as it shows now drawn on `exit`'s picture of the match, the menu
    // over it too while that still opens.
    [[nodiscard]] std::expected<void, std::string> draw_match(MatchScreen& left, const MatchExit& exit);
    // Whether the round the lobby handed over loads.
    [[nodiscard]] bool loading_round() const;
    // The loading screen's steps since the last frame, and once its match is
    // loaded, or at once when `wait`, the match's screen; or, when it
    // doesn't load, the menu it started from, and a toast that says why.
    void follow_loading(bool wait);
    // What follows the screen shown, once a frame: the window's hold of the
    // mouse and its text input, what the menu's pages read, and whose sound
    // is heard.
    void follow_screen();
    // From a match left, back to the menu: to Match setup from a match this
    // machine played, between its rounds or once it is over as the round
    // ended it, to the Replays page from a recording, and to the lobby from
    // a round of an online match.
    void leave_match();
    // The offline round left counted, as WA's offline screen counts it: the
    // match as Match setup shows it between its rounds or over, or none for
    // a round that didn't end. `saved` is its recording.
    [[nodiscard]] std::optional<MatchRounds> count_offline_round(std::optional<game::SavedRecording>&& saved);
    // A match over adds its teams' statistics to the saved teams, `last`
    // its last round and `totals` its totals, as WA's end screens do as they
    // open; a failure is told, as WA's error box does.
    void save_statistics(const game::PlayedRound& last, const game::MatchTotals& totals);
    // The recording of a match this machine plays is saved, as the match
    // is left or the app quits during it; a failure is told. What was
    // saved.
    [[nodiscard]] std::optional<game::SavedRecording> save_recording();
    // The look a match's keys left is kept for the next, as WA saves its
    // options after every match.
    void keep_match_look();
    // The round the lobby of the game hosted or joined handed over is set
    // up, and loads on the loading screen in the menu's place, its peers
    // told how far; one that doesn't start is given back as a round that
    // didn't end, and a toast says why.
    void play_round();
    // The round's match, set up.
    [[nodiscard]] std::expected<game::Match, std::string> round_match(const wormnet::LobbyRound& round);
    // The round loaded did not start, for `reason`: given back, with a toast
    // that says why, from the menu shown again.
    void round_not_started(std::string_view reason);
    // The round handed over is given back as one that didn't end, for
    // `reason`: a game joined ends, and its toast says why; a game hosted
    // closes, and what a toast says of it is returned.
    [[nodiscard]] std::optional<Toast::Words> refuse_round(std::string&& reason);
    // The game whose lobby the lobby page shows: the one joined, while the
    // player is in one, else the one hosted. Only one of the two has a
    // lobby at a time.
    [[nodiscard]] LobbyGame& lobby_game();
    // The round a match plays ends: its session goes, the online match
    // counts it, its teams' statistics saved once it ended the match, the
    // game hears how it ended, and the menu shows again on the lobby. One
    // stopped where the sim did a step it doesn't do yet is refused, for that
    // reason.
    void end_round();
    // Stopped, the app's frames only take the game it hosted off WormNET's
    // list: out of sight, without its music, and deaf to what is pressed.
    void wait_for_wormnet();
    // Add a team's list: the game folder's saved teams.
    void list_saved_teams();
    // `change` made to the saved teams, read first if they aren't held. Why
    // not.
    template <typename Change>
    [[nodiscard]] std::expected<void, std::string> with_team_store(Change&& change);
    // After a change refused because another program changed the team
    // file, the file is read again and Add a team lists it: its teams may be
    // in other slots now, so the match's saved teams go. A change refused
    // for another reason keeps the store, and the slots it numbers.
    void read_changed_teams();
    // The Match setup's scheme stepped (ScreenRequest::STEP_SCHEME), through
    // the scheme files read now; a toast says which one couldn't be.
    void step_scheme();
    // The lobby's scheme stepped through the scheme files read now; a toast
    // says which one couldn't be.
    void step_lobby_scheme(match_setup::StepWay way);
    void tell_passed_schemes(std::span<const game::UserScheme> files, std::span<const std::string> passed);
    // The game's built-in schemes, read from game_folder_'s WA.exe once a
    // folder, or why they don't read.
    [[nodiscard]] const std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure>& game_builtins();
    // A built-in scheme chosen and not stepped takes the game's bytes, as
    // the game in game_folder_ has it.
    void read_builtin_schemes();
    // The scheme saved as the name Match setup's scheme window asks for
    // (ScreenRequest::SAVE_SCHEME): over a file of that name once the
    // window asked, or a toast that says why not.
    void save_scheme();
    // The scheme's file deleted (ScreenRequest::DELETE_SCHEME), or a toast
    // that says why not.
    void delete_scheme();
    // The Map editor's saved maps (ScreenRequest::LIST_SAVED_MAPS,
    // LOAD_SAVED_MAP, SAVE_MAP, DELETE_SAVED_MAP): the rows of the folder
    // its window shows, the map it asks for loaded, the map saved as the
    // name it asks for, over a file of that name once it asked, or the map
    // it asks of deleted. A toast says why one wasn't.
    void list_saved_maps();
    // The Map editor's Import (ScreenRequest::LIST_IMPORT_PICTURES, then the
    // window's work): the pictures in User\Import; the picture it asks for
    // read for the editor, or a toast that says why not; and the picture
    // read cut. The work runs at the start of the next handle_events, after a
    // frame has shown it under way.
    void list_import_pictures();
    void do_import_work();
    void read_import_picture();
    void load_saved_map();
    void save_map();
    void delete_saved_map();
    // The Team editor's team, saved in the game folder's team file, or a
    // toast that says why not.
    void save_team();
    void delete_team();
    // The saved team at `place`, chosen on Add a team over the lobby, brought
    // into the lobby of the game hosted, which then shows again.
    void bring_team(MenuScreen& menu, std::size_t place);
    // `folder` is WA's from now on: kept in the settings, and the menu's
    // sounds and sky are its.
    void use_game_folder(const std::filesystem::path& folder);
    // The settings as the Settings sections show them: with the run's game
    // folder, which --game-dir may name in place of the one they keep.
    [[nodiscard]] Settings shown_settings() const;
    // From the Welcome page to the menu's tabs, on the Game page.
    void leave_welcome();
    // What the menu shown chose for the next match is kept, as another
    // screen takes its place.
    void keep_menu_choices();
    // The sound's volume `which` set to `volume`, held to 0 to full and to
    // the sliders' steps: kept and shown, and the menu's heard at once.
    void set_volume(Settings::Sound::Volume which, int volume);
    // The interface drawn at `scale` from the next frame, kept, saved and
    // shown.
    void set_ui_scale(Settings::UI::Scale scale);
    // The player's name as typed, kept and asked with from the next list of
    // the games to join.
    void set_player_name(std::string&& name);
    // The window's frames with vsync or without from the next one, kept,
    // saved and shown. A GPU that can't change it keeps it as it is, the
    // setting too, and a toast says why.
    void set_vsync(bool vsync);
    // Matches load in the modern way, or on WA's loading screen, from the
    // next one on.
    void set_modern_loading(bool modern);
    // The window moved to the screen `name` names, kept, saved and shown. A
    // window that can't move stays where it is, and a toast says why.
    void set_screen(const std::string& name);
    // The screens connected and the window's on the Display section.
    void show_screens_now();
    // The worlds drawn by `backend` from the next frame on, kept, saved and
    // shown; on SDL, another `gpu_driver` is kept for the next run, which
    // takes it, and the CPU keeps the one kept.
    void set_renderer(game::DrawBackend backend, const std::string& gpu_driver);
    // The renderer kept and the GPU driver running on the Display section.
    void show_renderers_now();
    // The menu's music heard in the background or not, at once, kept, saved
    // and shown.
    void set_sound_in_background(bool heard);
    // Games hosted in a WormNET room through the WormNAT2 proxy or directly,
    // from the next one hosted, kept, saved and shown.
    void set_wormnat2(bool wormnat2);
    // A match drawn with `look` from the next one played, kept, saved and
    // shown.
    void set_match_look(const game::MatchLook& look);
    // Settings::reset carried out: the window leaves fullscreen, and each
    // setting is set as its own control sets it.
    void reset_settings();
    // The Reset all settings button at `step`, kept and shown.
    void set_reset_step(ResetStep step);
    // A Controls row's column asks for the next key or button pressed,
    // which every press goes to until it is answered.
    void ask_control(ControlAsked asked);
    // The question's answer to a press, or to a key let go (a screen row's
    // lone modifier), carried out: heard, and a control bound kept, saved
    // and shown.
    void answer_control(std::optional<controls::Control> pressed);
    void let_go_of_control(std::optional<controls::Control> released);
    // What `answer` asks for: its sound, and `bindings` kept once it bound.
    void follow_answer(ControlAnswer answer, const controls::BindingSet& bindings);
    // The player's controls, kept, saved and shown.
    void set_bindings(const controls::BindingSet& bindings);
    // The pages laid out at the frame's `size`, and the scale they take
    // shown on the Display section once it changes.
    void update_ui(const sdl::PixelSize& size);

    // The hints show the gamepad's buttons when `pad`, else the keys.
    void use_pad(bool pad);
    // Whether the interface took SDL's event: the screen or a page used what
    // it is to the interface, or the interface holds the input.
    template <typename Happened>
    bool to_interface(const Happened& happened);
    // The same for a gamepad's event. On the HUD the game has the gamepads,
    // so a direction pressed there doesn't repeat, not even into a menu that
    // opens while it's held.
    template <typename Happened>
    bool gamepad_to_interface(const Happened& happened);
    // A gamepad's direction held on a menu or a dialog repeats there.
    void repeat_gamepad();

    sdl::Video video_;
    sdl::Gamepads gamepads_;
    sdl::Window window_;
    sdl::GpuDevice device_;
    // SDL's names for the GPU driver the device is on, and for the drivers
    // the Display section offers (sdl::gpu_drivers).
    std::string gpu_driver_;
    std::vector<std::string> gpu_drivers_;
    sdl::Swapchain swapchain_;
    // After the device and the swapchain it draws with, so it goes before them.
    rmlui::UI ui_;
    ui::UIInput ui_input_;
    // Whether a gamepad was used last, which the menu's hints show.
    bool pad_used_ = false;
    // The games the WormNET page lists.
    JoinGames join_games_;
    // The game the player hosts, and the game the player joined. Before the
    // screens, so they go after them: a round's match plays on their
    // connections.
    HostGame host_game_;
    JoinedGame joined_game_;
    // After the interface it shows its pages on, so it goes before it.
    Screen screen_;
    // The lens of the modern ways into a match and out of it, or why the
    // GPU can't make it, once it was wanted.
    std::optional<std::expected<gpu::Lens, std::string>> lens_;
    // The menu as the match it loaded was ready, over the screen until it
    // has opened over the match; and the match as it was left, under the
    // menu until the menu has closed in over it. They borrow lens_, declared
    // before them so that it outlives them.
    std::optional<Porthole> entrance_;
    std::optional<MatchExit> exit_;
    // The menu whose lobby's round a match plays, kept while the match takes
    // its place.
    std::optional<MenuScreen> round_menu_;
    // The online match the lobby's rounds are of.
    OnlineMatch online_;

    // The offline match Match setup started, until it ends.
    std::optional<OfflineMatch> offline_;
    // What the match loading is for, while it loads.
    LoadingFor loading_for_;
    // Whether the window is in front, as its focus events say: a loading
    // screen draws its icon only then, as WA's does.
    bool in_front_ = false;
    // The time of the last frame: a loading round's peers are told on it.
    std::uint64_t now_ms_ = 0;
    Settings settings_;
    bool settings_changed_ = false;
    // The scale the Display section shows in use.
    float shown_ui_scale_ = 0.0F;
    // A volume moved or the name typed since the last advance, and when the
    // last of them was, in the app's milliseconds, until the settings say so.
    bool held_change_ = false;
    std::optional<std::uint64_t> held_change_at_;
    // The run's game folder, which everything of the game is read from and
    // written to: --game-dir's, or else the settings' own, until a folder is
    // chosen in the General section. The settings keep their own.
    std::filesystem::path game_folder_;
    // Where the pages' files are, for a menu shown again.
    std::filesystem::path pages_folder_;
    // What the Welcome page shows while it is the menu's page.
    std::optional<WelcomeShown> welcome_;
    // The recordings the Replays page lists, a row each, and what the files
    // of the rows lit so far told, until the list is read again.
    std::vector<game::ReplayEntry> replays_;
    // Until another control is lit or the General section is left. The app
    // keeps which press is which: the page shows it a frame later.
    ResetStep reset_step_ = ResetStep::NONE;
    // The Controls row's column asking for a press, until it has one.
    ControlQuestion control_question_;
    std::map<std::size_t, std::optional<game::ReplayFacts>> replay_facts_;
    // The maps of the rows lit, read while the frames go on; the map of the
    // row lit last shows on the card once it is read.
    ReplayMaps replay_maps_;
    // Whether GitHub has a newer release, read once as the app starts.
    update::UpdateCheck update_check_;
    // Opens an address in the player's browser (AppOptions::open_url).
    std::function<std::expected<void, std::string>(std::string_view)> open_url_;
    // What Match setup chose, kept while a match takes the menu's place, and
    // handed to the menu shown next.
    MatchChoices match_choices_;
    // The game folder's saved teams, read once, as the game holds them.
    std::optional<game::TeamStore> team_store_;
    // The match's map, built while the frames go on, or the Map editor's.
    MatchMaps match_maps_;
    // The Map editor's Shopper maps, made the same way.
    ShopperMaps shopper_maps_;

    // The page showing a map, by its model, the map it shows, and the map
    // kept built beside it.
    struct MapShown {
        std::string_view model;
        game::MatchMapSource source;
        std::optional<game::MatchMapSource> kept;

        bool operator==(const MapShown&) const = default;
    };

    std::optional<MapShown> map_shown_;
    bool replays_shown_ = false;
    // The recording lit last, or played, for the page to light its row again
    // as it shows again: after another tab's page or after its match.
    std::filesystem::path lit_file_;
    // The row whose recording didn't play, until the list is read again, and
    // what the toast says of it.
    std::optional<std::size_t> refused_row_;
    Toast::Words refused_;
    // The team whose pictures the Team editor shows, while it shows.
    std::optional<assets::Team> pictured_team_;
    // The built-in graves' pictures, read as the Team editor opens.
    game::BuiltInGraveIcons editor_graves_{};
    // The game folder whose WA.exe the Weapons page's icons were read from.
    std::optional<std::filesystem::path> weapon_icons_folder_;
    // The game folder whose WA.exe the built-in schemes were read from, and
    // the built-ins it holds.
    std::optional<std::filesystem::path> builtins_folder_;
    std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure> builtins_ =
        std::unexpected(assets::BuiltinSchemesFailure{.error = assets::BuiltinSchemesError::NO_PROGRAM});
    // Says why a recording didn't play.
    Toast toast_;
    // Tells of palette rendering and of ordinary lighting in place of global
    // illumination, which keeps the saved switch.
    FallbackNotices fallback_notices_;
    // Names this build over a match that SDL draws.
    MatchMark match_mark_;
    // Over the menu while a match loading makes its land.
    ShownPage please_wait_;
    // In the corner of the menu while a match loads in the modern way.
    ShownPage loading_spinner_;
    sdl::FolderDialog folder_dialog_;
    AppSound sound_;
    game::GameInput game_input_;
    // The window holds the mouse for a match this machine plays, and takes
    // typed text for its chat line.
    bool mouse_held_ = false;
    bool chat_typing_ = false;
    FramePace frame_pace_;
    bool running_ = true;
    // The window went as the app stopped.
    bool hidden_ = false;
    std::optional<std::string> failure_;
};

}  // namespace wh::app
