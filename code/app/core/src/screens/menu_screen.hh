// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <match/match_rounds.hh>
#include <online/password_window.hh>
#include <pages/map_files_window.hh>
#include <pages/scheme_rules_page.hh>
#include <pages/scheme_window.hh>
#include <screens/menu_world.hh>
#include <screens/screen_request.hh>
#include <screens/stage_view.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/maps/map.hh>
#include <wh/assets/pictures/rgb_picture.hh>
#include <wh/game/maps/map_edit.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/match/match_teams.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/game/teams/own_grave.hh>
#include <wh/game/teams/team_edit.hh>
#include <wh/game/teams/team_flags.hh>
#include <wh/game/teams/team_samples.hh>
#include <wh/game/teams/team_slots.hh>
#include <wh/game/teams/team_sounds.hh>
#include <wh/game/world/draw_backend.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/match_setup/scheme_rules.hh>
#include <wh/match_setup/scheme_weapons.hh>
#include <wh/menu/menu.hh>
#include <wh/menu/menu_action.hh>
#include <wh/menu/menu_page.hh>
#include <wh/rmlui/page_box.hh>
#include <wh/rmlui/ui.hh>
#include <wh/sdl/gpu/frame.hh>
#include <wh/sdl/gpu/gpu.hh>
#include <wh/shopper_map_generator/shopper_map.hh>
#include <wh/ui/input.hh>
#include <wh/ui/sound.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::app {

namespace test {
struct AppAccess;
}  // namespace test

// What Match setup chose for the next match. It outlives a menu: the app
// keeps it while a match takes the menu's place, and hands it to the next.
struct MatchChoices {
    game::MatchScheme scheme;
    game::MatchTeams teams;
    // The store slots of the saved teams for this run, which the match's
    // teams name them by.
    game::TeamSlots slots;
    // The match's map (game::build_match_map), once the app has rolled one
    // or the Map editor made one.
    std::optional<game::MatchMapSource> map;

    bool operator==(const MatchChoices&) const = default;
};

// What Match setup's scheme window asks the app to save the scheme as
// (ScreenRequest::SAVE_SCHEME): a name game::user_scheme_name took, and
// whether over a file of that name.
struct SchemeSave {
    std::string name;
    bool over = false;

    bool operator==(const SchemeSave&) const = default;
};

// The lobby's map, as the game hosted has it: its name in the map library,
// empty for a map file; the seed picked for it, none until one is; and the
// last map file the host made in the game, if any (HostGame::own_map).
struct LobbyMap {
    std::string name;
    std::optional<std::uint32_t> seed;
    std::optional<game::MapFile> own;

    bool operator==(const LobbyMap&) const = default;
};

// What a menu opens on.
struct MenuScreenOptions {
    // The folder of the menu's pages.
    std::filesystem::path folder{};
    // The tab whose page shows first.
    menu::MenuTab tab = menu::MenuTab::GAME;
    // The Game tab opens on Match setup, as after a match played there.
    bool on_match_setup = false;
    // The choices Match setup starts on: the app hands each menu the choices
    // the one before it left, so a match played keeps them.
    MatchChoices choices{};
    // An offline match between its rounds, or over: Match setup shows it,
    // lit on its big button (pages/match_setup_page.hh).
    std::optional<MatchRounds> rounds{};
};

// The menu: its state, its pages, and the world under them. Each page shows
// in place of the one before.
class MenuScreen {
public:
    // Shows the page of the options' tab, from the pages in their folder.
    // The Settings, the Replays and the Match setup pages read the app's
    // models (pages/settings_page.hh, pages/replays_page.hh,
    // pages/match_setup_page.hh).
    [[nodiscard]] static std::expected<MenuScreen, std::string> create(rmlui::UI& ui, const MenuScreenOptions& options);
    // Shows the Welcome page, which reads the app's welcome model
    // (pages/welcome_page.hh), with no tabs until WA's folder is set.
    [[nodiscard]] static std::expected<MenuScreen, std::string> create_welcome(rmlui::UI& ui,
                                                                               const std::filesystem::path& folder);
    // The menu's page goes, for a screen that shows none.
    static void hide(rmlui::UI& ui);

    // The page the menu is on shows again, after a screen that showed none.
    [[nodiscard]] std::expected<void, std::string> show_again(rmlui::UI& ui) const { return show(ui, page()); }

    // The element of the menu's page that `id` names takes the focus
    // (rmlui::UI::focus). Whether there is one to take it.
    [[nodiscard]] static bool focus(rmlui::UI& ui, std::string_view id);
    // The id of the element of the menu's page that has the focus
    // (rmlui::UI::focused).
    [[nodiscard]] static std::string focused(const rmlui::UI& ui);

    // The menu's own keys and buttons, heard before the pages: Escape and B
    // go back, Page Up and Page Down and the shoulders go through the tabs,
    // and Q and E and the triggers through the shown tab's sections, each
    // once a press. Whether the screen took the event. While a dialog shows
    // or a text field has the focus, they're theirs.
    [[nodiscard]] bool apply_input(const ui::Event& event, rmlui::UI& ui);
    // The sounds the menu's own keys and buttons asked for since the last
    // call, in order: a click for each press that took the menu to another
    // page, as a click on that page's tab sounds. A press that leaves it
    // where it is, as Escape on the Game page, sounds nothing.
    [[nodiscard]] std::vector<ui::Sound> take_sounds();
    // What one of the pages' actions (rmlui::UI::take_actions) asks of the
    // app. A tab's page shows; a Match setup stepper steps the scheme, and a
    // Teams control the teams; a saved team chosen on Add a team goes in, and
    // the page goes back to Match setup with the team lit (over the lobby,
    // the app brings it: team_brought); a rule's stepper
    // steps it, and a group chosen shows with its first rule lit. New random
    // map asks the app for a new seed (ScreenRequest::NEW_MAP), as the Map
    // editor's shape does for a new map (ScreenRequest::ROLL_MAP); its other
    // controls change its map, and USE THIS MAP makes it the match's, or
    // over the lobby asks the app to make it the game's
    // (ScreenRequest::USE_LOBBY_MAP). The host's Map row on the lobby opens
    // the Map window, whose New random map asks the app for a map for the
    // game (ScreenRequest::NEW_MAP), and whose other rows open the Map
    // library and the Map editor over the lobby. START
    // THE GAME asks the app to play the match chosen
    // (ScreenRequest::START_MATCH). An action the menu has no name for does
    // nothing.
    [[nodiscard]] ScreenRequest apply_action(std::string_view action, rmlui::UI& ui);

    [[nodiscard]] menu::MenuPage page() const { return menu_.page(); }

    // Whether the Game tab is on the lobby, or on Add a team over it
    // (menu::Menu::holds_lobby): the game hosted stays open meanwhile.
    [[nodiscard]] bool holds_lobby() const { return menu_.holds_lobby(); }

    // The page `tab` shows: the page shown, under it, or the page it was
    // left on.
    [[nodiscard]] menu::MenuPage page_in(menu::MenuTab tab) const { return menu_.page_in(tab); }

    // On Match setup, the window of the control the focus lit, `about` as
    // its focus-shows names it ("new-map", "team-worms"), is the one shown
    // where they take turns, as the mouse or the arrows got there: on a
    // wide window the class would stay with the one Q or E went to.
    void follow_lit_control(std::string_view about, rmlui::UI& ui);
    // On the scheme's weapons, the card and the footer tell about the tile
    // or switch with the focus, and still about it while the pointer is off
    // the controls; with the focus on another control, as a tab, about none.
    void follow_lit_weapon(rmlui::UI& ui);
    // On the Welcome page, the foot says to type while the name's field has
    // the focus, and offers the folder's keys again once it hasn't, as when
    // a click elsewhere takes it.
    void follow_typing(rmlui::UI& ui);
    // The control the focus lit on the shown page is the one its tab lights
    // again, chosen after another tab; one on the tab bar is not, so a tab
    // left from there lights the page's last. The lobby's Say, once left,
    // goes back to the tab.
    void follow_focus(const rmlui::UI& ui);

    // The scheme Match setup shows, and the match will play by, and the
    // teams it puts in the match.
    [[nodiscard]] const MatchChoices& choices() const { return choices_; }

    // The offline match Match setup shows between its rounds, or over; none
    // once the match ended. While it shows, the scheme, the teams and the
    // map don't change, and Match setup isn't left for another tab or page:
    // what would do either is refused. The big button
    // starts the next round (ScreenRequest::START_MATCH), or once the match
    // is over ends it, as does End the match under it; B or Esc lights End
    // the match, and again with it lit ends the match.
    [[nodiscard]] const std::optional<MatchRounds>& rounds() const { return rounds_; }

    // The saved teams Add a team and Your teams offer, as the app's store
    // holds them, in `slots`, or why it couldn't read them
    // (ScreenRequest::LIST_SAVED_TEAMS); the first row takes the focus.
    // Without `can_edit` the Team editor opens on none of them, as none could
    // be saved back.
    void list_saved_teams(std::expected<std::vector<assets::Team>, std::string>&& saved, const game::TeamSlots& slots,
                          rmlui::UI& ui, bool can_edit = true);
    // The match's teams go, as another game folder's saved teams take their
    // places, and the match between its rounds ends; the Game tab, left on
    // the saved teams, opens on its first page.
    void drop_teams();

    // The saved teams Add a team and Your teams list, in the file's order.
    [[nodiscard]] const std::vector<assets::Team>& saved_teams() const { return saved_; }

    // Whether the page shown lists the saved teams, Add a team or Your
    // teams.
    [[nodiscard]] bool shows_saved_teams() const;

    // The teams in the lobby of the game the player hosts, once a frame while
    // the Game tab holds the lobby: Add a team over the lobby shows which
    // saved teams can go in, and back from it lights Add your team.
    void follow_lobby_teams(std::vector<wormnet::LobbyTeamRow>&& teams, rmlui::UI& ui);
    // The scheme of the game the player hosts, kept in sync for the scheme's
    // rules and weapons pages opened over the lobby.
    void follow_lobby_scheme(const game::MatchScheme& scheme, rmlui::UI& ui);
    // Whether the active lobby is a hosted WORMHEAD lobby, enabling the
    // WORMHEAD tab on the scheme's pages; false keeps WA compatibility lobbies
    // and joined clients free of it.
    void follow_lobby_wormhead(bool wormhead, rmlui::UI& ui);

    [[nodiscard]] const game::MatchScheme& lobby_scheme() const { return lobby_scheme_; }

    // The saved team chosen on Add a team over the lobby went in, and took
    // place `place` on its Teams panel: the lobby shows again, the team lit.
    // With no place it can't go now, as one is on its way: Add a team stays,
    // and says so with the refused sound.
    void team_brought(std::optional<std::size_t> place, rmlui::UI& ui);
    // The game joined or hosted ended by itself: shown on the lobby, the
    // page goes back to the WormNET page.
    void game_ended(rmlui::UI& ui);
    // Once a frame: Host a game's opening window while WormNAT2 or WormNET
    // opens a hosted game. As it opens, the focus goes to its CANCEL; as it
    // closes or fails without opening, to HOST GAME.
    void follow_opening_window(bool opening, rmlui::UI& ui);
    // Moves Host a game to the lobby once its opening game opens, whether Host
    // a game or another tab is shown.
    void open_hosted_lobby(rmlui::UI& ui);

    [[nodiscard]] bool take_opening_cancelled() { return std::exchange(opening_cancelled_, false); }

    // Once a frame: the lobby's password window. As it opens, the focus goes
    // to its box, as WA.exe's join dialog's does, and as it closes, to the
    // tab: at once on the lobby, or as the player comes back to it from
    // another tab. Each second it counts down, it ticks, as WA.exe's does.
    void follow_password_window(const PasswordWindow& window, rmlui::UI& ui);
    // Once a frame: whether back on the lobby asks before it closes or
    // leaves the game, as between rounds. Back then shows a window that
    // asks, lit on its CANCEL; back again, or CANCEL, puts it away, and the
    // control lit before takes the focus again. While back doesn't ask, or
    // the lobby is left for another tab, the window goes.
    void ask_before_leaving(bool asks, rmlui::UI& ui);
    // Once a frame: the players the host may send away now, by nick
    // (HostGame::removable_players), the host's own row left out. A press on
    // one's row opens a window that asks, lit on its CANCEL; CANCEL or back
    // puts it away and lights the row again, and REMOVE asks the app to send
    // the player away (ScreenRequest::REMOVE_PLAYER). The window goes as the
    // player does, or as the lobby is left for another tab.
    void follow_removable_players(std::vector<std::string>&& nicks, rmlui::UI& ui);
    // The player REMOVE last asked to send away, once a call.
    [[nodiscard]] std::string take_player_removed();

    // The scheme steps the way its stepper asked (ScreenRequest::STEP_SCHEME),
    // through the built-ins and then `files`, the player's scheme files; the
    // names of the files that couldn't be read, passed over.
    [[nodiscard]] std::vector<std::string> step_scheme(const assets::BuiltinSchemes& builtins,
                                                       std::span<const game::UserScheme> files, rmlui::UI& ui);
    // The scheme, if a built-in not stepped, takes the game's `builtins`'
    // bytes (game::MatchScheme::read_builtin).
    void read_builtin_scheme(const assets::BuiltinSchemes& builtins, rmlui::UI& ui);

    // While Match setup's scheme window asks to save the scheme
    // (ScreenRequest::SAVE_SCHEME), the name it asks for.
    [[nodiscard]] const std::optional<SchemeSave>& scheme_save() const { return scheme_save_; }

    // The name asked is saved already: the window asks whether to save over
    // it, as WA's Save does.
    void ask_save_over(rmlui::UI& ui);
    // The scheme was saved as the name asked: the window closes, and the
    // scheme is the file's.
    void scheme_saved(rmlui::UI& ui);
    // The scheme's file was deleted (ScreenRequest::DELETE_SCHEME), or
    // couldn't be, which the app says: the window closes, and once deleted
    // the scheme is no file's.
    void scheme_deleted(bool deleted, rmlui::UI& ui);

    // The Map editor's window of saved maps: the folder it lists and the
    // map it asks for (ScreenRequest::LIST_SAVED_MAPS, LOAD_SAVED_MAP,
    // SAVE_MAP and DELETE_SAVED_MAP).
    [[nodiscard]] const MapFilesWindow& map_files() const { return map_files_; }

    // The rows of its folder, as the app listed them: the first is lit.
    void show_saved_maps(std::vector<game::SavedMapEntry> rows, rmlui::UI& ui);
    // The map asked for was loaded: the editor edits it, and the window
    // closes.
    void saved_map_loaded(game::MapEdit&& map, rmlui::UI& ui);
    // The name asked is saved already: the window asks whether to save over
    // it, as WA's Save does.
    void ask_save_map_over(rmlui::UI& ui);
    // The map was saved as the name asked: the window closes.
    void map_saved(rmlui::UI& ui);
    // The pictures in User\Import (ScreenRequest::LIST_IMPORT_PICTURES), each
    // its whole file name: the first is lit.
    void show_import_pictures(std::vector<std::string> names, rmlui::UI& ui);
    // The picture the window's work READ asks for was read: one of a map's
    // size waits to be cut; for another, the window asks how to fit it first.
    void import_picture_read(assets::RgbPicture&& picture, rmlui::UI& ui);
    // It wasn't read, which the app says: back to the list.
    void import_picture_unread(rmlui::UI& ui);
    // The window's work CUT: the picture read makes the editor's colour map,
    // fitted as the window says (assets::import_picture), and the window
    // closes.
    void cut_import_picture(rmlui::UI& ui);
    // The map asked was deleted, or couldn't be, which the app says: back to
    // the list, which the app lists again.
    void saved_map_deleted(rmlui::UI& ui);

    // The match's map is the one `seed` rolls, from now on: a random one
    // again, as Match setup says.
    void new_map(std::uint32_t seed, rmlui::UI& ui);

    // On the Map library, the map of the row at `place`, which needs a seed
    // picked as it is lit: none when the row is lit already, when it is the
    // map chosen already (the match's, or over the lobby the lobby's once
    // its seed was picked), which keeps its seed, or off the page.
    [[nodiscard]] std::optional<std::string_view> library_seed_wanted(std::size_t place) const;

    // On the Map library, the map of the row at `place` is lit: the one
    // chosen already when it is that map, else that map with `seed`, the
    // seed the app picked for it as library_seed_wanted() asked
    // (match_setup::named_map_seed), as WA's map list picks one as a map is
    // chosen. A row lit again keeps its map; a row that wants a seed and has
    // none is not lit.
    void light_library_map(std::size_t place, std::optional<std::uint32_t> seed);

    // The lobby's map, once a frame while the Game tab holds the lobby: the
    // Map library over the lobby marks it as chosen, and the Map editor
    // over the lobby opens on it while it is the host's own.
    void follow_lobby_map(LobbyMap&& map);

    // The map USE THIS MAP of the Map editor over the lobby made the game's
    // (ScreenRequest::USE_LOBBY_MAP): the last one, none before.
    [[nodiscard]] const std::optional<game::MapFile>& used_map() const { return used_map_; }

    // The map the Map library's lit row shows, while it shows one.
    [[nodiscard]] const std::optional<game::LibraryMap>& library_lit() const { return library_lit_; }

    // The map a row of the Map library asked to choose (ScreenRequest::
    // PICK_LIBRARY_MAP), while the app picks its seed.
    [[nodiscard]] const std::optional<std::string_view>& library_pick() const { return library_pick_; }

    // The map asked to choose, when choosing it needs a seed the app picks:
    // none when the lit card's map is taken as it shows, or no row asked.
    [[nodiscard]] std::optional<std::string_view> library_pick_seed_wanted() const;

    // The map asked for is chosen: the lit one, as its card shows it, or
    // with `seed`, as is the map chosen already (the match's, or over the
    // lobby the game's) chosen again. Over Match setup it is the match's
    // from now on, and over the lobby the app gives it to the game hosted.
    // The page under shows again, the control that opened the Map library
    // lit. The map chosen; none when no row asked for one, or when the map
    // wants a seed and has none.
    std::optional<game::LibraryMap> choose_library_map(std::optional<std::uint32_t> seed, rmlui::UI& ui);

    // The map the Map editor shows, while it shows one.
    [[nodiscard]] const std::optional<game::MapEdit>& map_edit() const { return map_edit_; }

    // The Map editor's map is a new one of the shape asked for
    // (ScreenRequest::ROLL_MAP), from `seed` and `object_seed`. A Shopper
    // map's land is then to be made (game::MapEdit::making).
    void roll_map(std::uint32_t seed, std::uint32_t object_seed, rmlui::UI& ui);
    // Whether the Map editor's map still waits for that Shopper map's land: not
    // once the editor is left or another map chosen.
    [[nodiscard]] bool awaits_shopper_map(const shopper_map_generator::ShopperMapRequest& map) const;
    // The Shopper map `map` was made: its land, or none. The Map editor's map
    // becomes it, if it still awaits that one. What the app is to do then:
    // USE THIS MAP or Save this map, pressed while the land was being made,
    // waited for it.
    [[nodiscard]] ScreenRequest shopper_map_made(const shopper_map_generator::ShopperMapRequest& map,
                                                 std::optional<std::vector<std::uint8_t>> land, rmlui::UI& ui);

    // The team the Team editor shows, while it shows one.
    [[nodiscard]] const std::optional<game::TeamEdit>& team_edit() const { return edit_; }

    // The graves of User\Graves the Team editor's grave steps round after
    // the game's (game::TeamEdit::list_own_graves). Whether its team lost
    // its own grave, whose file isn't listed: it shows Gravestone 1.
    bool list_own_graves(std::vector<game::OwnGrave>&& graves, rmlui::UI& ui);

    // The flags the Team editor's team's flag is looked up in
    // (game::TeamEdit::list_flags). Whether its flag changed: a saved team's
    // flag that isn't listed becomes game::DEFAULT_FLAG.
    bool list_team_flags(const std::vector<game::ListedFlag>& flags);

    // The speech banks and fanfares the Team editor's voice and fanfare
    // step round (game::TeamEdit::list_sounds).
    void list_team_sounds(std::vector<game::TeamSound>&& banks, std::vector<game::TeamSound>&& fanfares, rmlui::UI& ui);

    // The Team editor's worms that asked for random names
    // (ScreenRequest::RANDOM_NAMES) take them, the first from `draws[0]`, the
    // next from `draws[1]` (game::random_name), as typed in. Each draw is
    // its own, as WA.exe's are, so two worms may get the same name.
    void give_random_names(const std::array<std::uint32_t, assets::TEAM_WORM_COUNT>& draws, rmlui::UI& ui);

    // The Team editor's sample due by the last advance, once a call: a
    // sample of the voice or fanfare it steps to plays once its stepper has
    // stood still for SAMPLE_DELAY_MS, where WA.exe's editor plays one from
    // its Hear buttons beside the lists. None once the editor closed.
    [[nodiscard]] std::optional<game::TeamSample> take_sample_due();
    static constexpr std::uint64_t SAMPLE_DELAY_MS = 500;

    // The Team editor's team is saved, in the game's team file as in the
    // match, and `saved` in `slots` are the teams the app's store holds now:
    // the page goes back to the list that opened the editor, Add a team or
    // Your teams, on the team's row.
    void team_saved(std::span<const assets::Team> saved, const game::TeamSlots& slots, rmlui::UI& ui);

    // The Team editor opens on `team`, a new team (ScreenRequest::NEW_TEAM),
    // which goes in the team file at the place of the lowest free store slot
    // once saved (game::TeamSlots::new_place).
    void edit_new_team(const assets::Team& team, rmlui::UI& ui);

    // The Team editor's team, which isn't in the match, is deleted from the
    // game's team file, leaving `saved` in `slots` in the app's store: the
    // page goes back to the list that opened the editor, on the row now in
    // its place.
    void team_deleted(std::span<const assets::Team> saved, const game::TeamSlots& slots, rmlui::UI& ui);
    // The team couldn't be deleted, which the app says: the window asking
    // goes, and the editor keeps the team.
    void team_kept(rmlui::UI& ui);
    // `saved` are the teams the app's store holds once the Team editor
    // changed its team there as it opened (game::TeamStore::hold), which a
    // team added to the match takes.
    void saved_teams_held(std::span<const assets::Team> saved);
    // Another program changed the game's team file, which the app reads
    // again: its teams may be in other slots now, so the match's saved
    // teams go, and the Team editor, whose team may not be at its place any
    // more, closes on the list that opened it.
    void saved_teams_changed(rmlui::UI& ui);

    // What the pages are drawn over from now on: the menu's world, or
    // nothing, where the screen keeps its clear colour.
    void show_world(std::optional<MenuWorld>&& world) { world_ = std::move(world); }

    [[nodiscard]] bool has_world() const { return world_.has_value(); }

    // The stage beside the Game page's kinds of game from now on: or none,
    // where the kinds of game keep the page's width.
    void show_stage(std::optional<StageView>&& stage, rmlui::UI& ui);

    [[nodiscard]] bool has_stage() const { return stage_.has_value(); }

    // The world and the stage drawn by `backend` from the next frame on,
    // their pictures made again on `device` for it (MenuWorld::set_backend,
    // StageView::set_backend): whether both are. A world switched before a
    // stage that can't be is put back.
    [[nodiscard]] bool set_backend(const sdl::GpuDevice& device, game::DrawBackend backend);

    // On the Game page, the stage's worm makes something of the control the
    // focus lit. The stage shows in the page's room for it, as the last
    // update laid the page out; in a room too small it doesn't, and the
    // kinds of game keep the page's width.
    void follow_stage(rmlui::UI& ui);

    // The world's steps due by `now_ms`, the app's milliseconds, and the
    // stage's while the Game page shows.
    void advance(std::uint64_t now_ms);

    // The world over the whole of `screen`, and over it, on the Game page,
    // the stage in the middle of its room, as large as it fits in whole
    // pixels and no larger than three of the sky's pixels a pixel, recorded
    // into `commands`, before the pages draw over them. Without either
    // nothing is drawn. One that fails to draw goes, with a warning, and the
    // pages draw on without it: an error is the frame's own.
    [[nodiscard]] std::expected<void, std::string> draw(const sdl::GpuDevice& device,
                                                        const sdl::CommandBuffer& commands,
                                                        const sdl::SwapchainTexture& screen);

    [[nodiscard]] std::optional<std::string> fallback_reason() const {
        return world_ ? world_->fallback_reason() : std::nullopt;
    }

    [[nodiscard]] std::optional<std::string> global_illumination_fallback_reason() const {
        return world_ ? world_->global_illumination_fallback_reason() : std::nullopt;
    }

private:
    // The tests' way to Match setup's choices without its pages.
    friend struct test::AppAccess;

    explicit MenuScreen(const std::filesystem::path& folder);

    // The saved teams and their slots as the app's store holds them, which
    // the menu keeps a copy of: the store can be read again while the menu
    // shows them.
    void take_saved_teams(std::span<const assets::Team> saved, const game::TeamSlots& slots);

    // Whether choosing the library's map `name` takes the lit card's map as it
    // shows: not for the map chosen already chosen again, the match's or over
    // the lobby the game's, which WA.exe's lists pick anew on a new seed (on
    // Match setup and on the host's lobby).
    [[nodiscard]] bool takes_lit_card(std::string_view name) const;

    // The menu as the action leaves it, with its page shown. A page that
    // can't be shown leaves the menu where it was.
    menu::MenuRequest apply(const menu::MenuAction& action, rmlui::UI& ui);
    // The same for a press of the menu's own keys and buttons, with its
    // click when it took the menu to another page.
    void press(const menu::MenuAction& action, rmlui::UI& ui);
    // Between an offline match's rounds, back on Match setup lights End the
    // match, and ends the match with it lit: whether `action` went to it.
    [[nodiscard]] bool back_between_rounds(const menu::MenuAction& action, rmlui::UI& ui);
    // The match between its rounds ends: Match setup is its own again, lit
    // on START THE GAME.
    void end_rounds(rmlui::UI& ui);
    // On Match setup the sections' keys and buttons go between its windows,
    // and on the scheme's pages through WA's rule groups, its weapons and
    // (when enabled) the WORMHEAD tab, going round.
    [[nodiscard]] bool switch_window(const menu::MenuAction& action, rmlui::UI& ui);
    // The scheme's rules show `section`, with its first rule lit.
    void show_rule_section(RulesSection section, rmlui::UI& ui);

    // Whether the WORMHEAD tab is shown and reachable on the scheme pages: in
    // local Match setup and in hosted WORMHEAD online lobbies.
    [[nodiscard]] bool shows_wormhead_tab() const { return !menu_.holds_lobby() || lobby_wormhead_; }

    // The scheme's weapons show `value`, the focus where it was.
    void show_weapon_value(match_setup::WeaponValue value, rmlui::UI& ui);
    void add_saved_team(std::size_t place, rmlui::UI& ui);
    // Add a team and Your teams show the saved teams, with the match's teams
    // or, over the lobby, the lobby's.
    void show_listed_teams(rmlui::UI& ui) const;
    // The Team editor on the lit team of Add a team or Your teams; whether
    // there is one.
    [[nodiscard]] bool open_team_editor(rmlui::UI& ui);
    // Whether Create a new team may open the Team editor: on Add a team or
    // Your teams, off the lobby, on a team file the game can read and save
    // that holds fewer than the 32 teams it keeps.
    [[nodiscard]] bool can_make_team() const;
    // Whether the Team editor's team is in the match.
    [[nodiscard]] bool editing_match_team() const;
    // The Team editor's window asks before its team is deleted, lit on its
    // CANCEL, or goes, and DELETE TEAM is lit again.
    void ask_delete(bool asking, rmlui::UI& ui);
    [[nodiscard]] std::expected<void, std::string> show(rmlui::UI& ui, menu::MenuPage page) const;
    // Y on the lobby: the focus goes to Say. Back from there takes it back
    // to the control lit before, while the focus stayed on Say since, or
    // else to the tab, as going back would close the game.
    void jump_to_say(rmlui::UI& ui);
    void leave_say(rmlui::UI& ui);
    // Back on the lobby while it asks before leaving: the window that asks
    // shows, or goes. While it shows, the menu's other keys do nothing.
    // Whether `action` went to it.
    [[nodiscard]] bool ask_leave(const menu::MenuAction& action, rmlui::UI& ui);
    void show_leave_window(bool shown, rmlui::UI& ui);
    // The host's Map window on the lobby shows, lit on its first row, or
    // goes, and the Map row is lit again. Back while it shows puts it away,
    // and the menu's other keys do nothing then: whether `action` went to
    // it.
    void switch_map_window(bool shown, rmlui::UI& ui);
    [[nodiscard]] bool close_map_window(const menu::MenuAction& action, rmlui::UI& ui);
    // The window that asks before a player is sent away shows, for `nick`,
    // lit on its CANCEL, or with none goes, and the control lit before is lit
    // again. Back while it shows puts it away, and the menu's other keys do
    // nothing then: whether `action` went to it.
    void show_remove_window(std::optional<std::string>&& nick, rmlui::UI& ui);
    [[nodiscard]] bool close_remove_window(const menu::MenuAction& action, rmlui::UI& ui);
    // What the scheme's window, or SAVE AS or DELETE, asked for.
    [[nodiscard]] ScreenRequest apply_scheme_window(const SchemeWindowAction& action, rmlui::UI& ui);
    [[nodiscard]] ScreenRequest apply_map_files(const MapFilesAction& action, rmlui::UI& ui);
    // The control to light once the saved maps' window changed from `before`.
    void light_map_files(std::optional<MapFilesWindow::Kind> before, rmlui::UI& ui);
    // The scheme's window opens as `window`, the focus on `lit`, or closes,
    // the focus going back to `lit`.
    void switch_scheme_window(std::optional<SchemeWindow> window, std::string_view lit, rmlui::UI& ui);
    // The map the Map library marks as chosen: over the lobby the lobby's,
    // else the match's when it is a library map. Its name, empty for none,
    // and the map with its seed, none while no seed is known.
    [[nodiscard]] std::string_view chosen_library_name() const;
    [[nodiscard]] std::optional<game::LibraryMap> chosen_library_map() const;
    // The place on the Map library of the map chosen, or the first.
    [[nodiscard]] std::size_t library_place() const;

    // The scheme edited on the rules and weapons pages: the lobby's over the
    // lobby, else Match setup's.
    [[nodiscard]] game::MatchScheme& active_scheme() { return menu_.holds_lobby() ? lobby_scheme_ : choices_.scheme; }

    [[nodiscard]] const game::MatchScheme& active_scheme() const {
        return menu_.holds_lobby() ? lobby_scheme_ : choices_.scheme;
    }

    std::filesystem::path folder_;
    menu::Menu menu_;
    // The control lit on each tab's page as it was left, by tab_index.
    std::array<std::string, menu::MENU_TABS.size()> lit_on_;
    std::vector<ui::Sound> sounds_;
    std::optional<MenuWorld> world_;

    std::optional<StageView> stage_;
    // The page's room for the stage, and whether the stage shows in it.
    std::optional<rmlui::PageBox> stage_room_;
    bool stage_shown_ = false;
    MatchChoices choices_;
    std::optional<MatchRounds> rounds_;
    // The way the scheme's stepper asked to step, until the app steps it.
    match_setup::StepWay scheme_way_ = match_setup::StepWay::UP;
    std::optional<SchemeWindow> scheme_window_;
    std::optional<SchemeSave> scheme_save_;
    MapFilesWindow map_files_;
    // The team whose colour, worms and handicap show.
    std::optional<std::size_t> open_team_;
    std::vector<assets::Team> saved_;
    // The lobby's teams, while the Game tab holds the lobby.
    std::vector<wormnet::LobbyTeamRow> lobby_teams_;
    std::string saved_problem_;
    bool saved_can_edit_ = true;
    std::optional<game::TeamEdit> edit_;

    // The sample the Team editor's last voice or fanfare step asks for, and
    // when the advance after it came, from which its stepper stands still.
    struct SampleAsked {
        game::TeamSample sample = game::TeamSample::VOICE;
        std::optional<std::uint64_t> at;
    };

    std::optional<SampleAsked> sample_asked_;
    std::optional<game::TeamSample> sample_due_;
    // The worms, by their names' index, that the Team editor last asked
    // random names for, until the app gives them.
    std::vector<std::size_t> names_asked_;
    // Whether the Team editor's window asks before its team is deleted.
    bool delete_asked_ = false;
    // The section of the scheme's rules shown.
    RulesSection rules_section_ = match_setup::RuleGroup::GAME;
    // The tab of the scheme's weapons shown.
    match_setup::WeaponValue weapon_value_ = match_setup::WeaponValue::AMMO;
    // The tile or switch of the scheme's weapons lit, which X acts on.
    std::string weapon_lit_;
    // Whether the Welcome page's foot says to type.
    bool typing_ = false;
    // The lobby's control lit as Y went to Say, while Say keeps the focus.
    std::string before_say_;
    // Host a game showed its opening window or the lobby its password window
    // at the last frame, and whether the focus is still to follow it, the page
    // being on another tab.
    bool opening_window_ = false;
    bool opening_focus_ = false;
    bool opening_cancelled_ = false;
    bool password_window_ = false;
    bool password_focus_ = false;
    // Back on the lobby asks before leaving; the window that asks shows, and
    // the control lit as it opened.
    bool asks_before_leaving_ = false;
    bool leave_asked_ = false;
    std::string before_leave_;
    // The seconds the window showed at the last frame, while they counted.
    std::optional<std::int64_t> password_seconds_;
    std::optional<game::MapEdit> map_edit_;
    // The Map library's maps in its order, its lit row's map, and the map a
    // row asked to choose.
    std::vector<std::string_view> library_maps_;
    std::optional<game::LibraryMap> library_lit_;
    std::optional<std::string_view> library_pick_;
    // The lobby's map, as follow_lobby_map() was told, whether the host's
    // Map window shows, and the map the Map editor over it last used.
    LobbyMap lobby_map_;
    // The lobby's scheme, as follow_lobby_scheme() was told or edited on the
    // rules and weapons pages over the lobby, and whether the lobby is a
    // hosted WORMHEAD lobby.
    game::MatchScheme lobby_scheme_;
    bool lobby_wormhead_ = false;
    bool map_window_ = false;
    // The players the host may send away, the player the window asks about
    // while it shows, the control lit before it, and the player REMOVE sent
    // away, until the app takes it.
    std::vector<std::string> removable_;
    std::optional<std::string> remove_asked_;
    std::string before_remove_;
    std::string removed_;
    std::optional<game::MapFile> used_map_;
    // The shape the Map editor's next map is rolled in.
    std::int32_t rolled_shape_ = 0;
    // USE THIS MAP or Save this map, pressed while the Map editor's Shopper
    // map is being made, which waits for it; empty when neither does.
    std::string waiting_action_;
};

}  // namespace wh::app
