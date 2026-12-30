// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <bots/bots.hh>
#include <online/game_schemes.hh>
#include <online/host_place.hh>
#include <online/lobby_game.hh>
#include <overlays/toast.hh>

#include <wh/app/hosting_options.hh>
#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/maps/map.hh>
#include <wh/game/maps/match_map.hh>
#include <wh/game/rounds/online_round.hh>
#include <wh/game/schemes/match_scheme.hh>
#include <wh/match_setup/quick_options.hh>
#include <wh/network/endpoint.hh>
#include <wh/network/name_lookup.hh>
#include <wh/protocol/wormnat/control.hh>
#include <wh/protocol/wormnet/http.hh>
#include <wh/rmlui/page_values.hh>
#include <wh/rmlui/ui.hh>
#include <wh/wormnet/lobby/hosted_lobby.hh>
#include <wh/wormnet/lobby/lobby_round.hh>

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::app {

// The game the player hosts in a WormNET room or on the local network: Host
// a game's name, password, in a room whether the game goes through WormNAT2,
// and its rules switch between WA compatibility and WORMHEAD rules
// (pages/host-game.rml), then the game and its lobby (pages/lobby.rml). The game opens as HOST GAME is pressed; while WormNAT2
// or WormNET opens it, Host a game shows its opening window, then moves to
// the lobby once the game opens. The game stays while the menu keeps its
// lobby: it closes once the Game tab leaves the lobby, by back, as the menu
// goes or as the app stops, and WormNET is told so on the frames after.
// A game that doesn't open says why on a toast, and Host a game is back.
// A player its lobby turns away is logged, and told of on a toast, with why.
class HostGame final : public LobbyGame {
public:
    // `wormnat2` as the settings keep it: whether a game hosted in a WormNET
    // room goes through the WormNAT2 proxy, or is hosted directly.
    HostGame(HostingOptions&& hosting, bool wormnat2);

    // Host a game shows for `place`: the name typed last, or else
    // "(player)'s game" by the `player`'s name, and the password typed last.
    // Names go without the spaces at their ends.
    void choose_place(const HostPlace& place, std::string_view player, rmlui::UI& ui);
    // Closes an opening game before it enters the lobby, showing Host a game
    // with no opening window again.
    void cancel(rmlui::UI& ui);
    // What the name's field says as it is typed in, and the password's. A
    // blank name is none typed.
    void type_name(std::string_view name);
    void type_password(std::string_view password);
    // Host a game's WormNAT2 switch set, which the page shows.
    void choose_wormnat2(bool wormnat2, rmlui::UI& ui);
    // Host a game's Rules switch (WA compatibility or WORMHEAD rules), which
    // the page shows.
    void choose_rules(bool wormhead_rules, rmlui::UI& ui);
    // HOST GAME: the game opens where it was chosen, by `player`'s name, at
    // the app's time the last frame was at. Host a game shows its opening
    // window while the game opens; once it is open, the lobby page shows it.
    // Its lobby starts as WA.exe's host screen does, on the built-in
    // Intermediate and an image landscape picked at random, whose seed is
    // picked from the machine's `random` bits by the map's table in the game
    // in `game_folder`, whose built-in schemes are `builtins`. A game hosted
    // before closes.
    void open(std::string_view player, const std::filesystem::path& game_folder, const assets::BuiltinSchemes& builtins,
              std::uint32_t random, rmlui::UI& ui);
    // What the lobby's Say says as it is typed in, and the line Enter sends
    // from it: the lobby's chat box says it to every player, and Say is
    // empty again.
    void type_line(std::string_view line) override;
    void say_line(std::string_view line, rmlui::UI& ui) override;
    // The teams in the lobby, in its order: none while no game is open.
    [[nodiscard]] std::vector<wormnet::LobbyTeamRow> teams() const override;
    // The player's saved team `team`, at `place` in the team file, brought
    // into the lobby, as WA.exe's host brings a team of its own: the place
    // it takes on the lobby's Teams panel. None while the lobby isn't open,
    // when it is full or holds a team of the name, and for a computer team.
    [[nodiscard]] std::optional<std::size_t> bring_team(std::size_t place, const assets::Team& team,
                                                        rmlui::UI& ui) override;
    // The lobby's team in slot `slot` pressed: its colour, worms and handicap
    // show under the teams, or go when they showed. The id of the control to
    // light then, when another: the open team's Colour. Nothing once the game
    // started, when no team changes, and the open team's controls go.
    [[nodiscard]] std::optional<std::string> open_team(std::size_t slot, rmlui::UI& ui);
    // The open team's colour, worms or handicap, a step up (1) or down (-1),
    // as WA.exe's host steps any team's: the colour and the handicap go
    // round, the worms stay at their ends. Nothing with no team open.
    void step_colour(std::int32_t step, rmlui::UI& ui);
    void step_worms(std::int32_t step, rmlui::UI& ui);
    void step_handicap(std::int32_t step, rmlui::UI& ui);
    // The open team out of the lobby, as WA.exe's host may take any team
    // out. The id of the control to light then: the place it left, which the
    // next team or Add your team takes. None with no team open.
    [[nodiscard]] std::optional<std::string> take_out_team(rmlui::UI& ui);
    // The players the host may send away now, by nick, the host's own row
    // left out: every other player's while the game is open in the lobby,
    // none between rounds or once a round started, as WA.exe's lobby list
    // is where the host sends one away.
    [[nodiscard]] std::vector<std::string> removable_players() const;
    // The player `nick` sent away (wormnet::HostedLobby::kick). Nothing for
    // one the host may not send away now.
    void remove_player(std::string_view nick, rmlui::UI& ui);
    // One more bot, a player the game plays itself (Bot), joins a lobby of
    // WORMHEAD rules, playing by the machine's `random` bits. Nothing while
    // the lobby has no place for one.
    void add_bot(std::uint32_t random, rmlui::UI& ui);
    // The lobby's I am ready switch: the host's ready flag turns over, once a
    // team is in the game.
    void press_ready(rmlui::UI& ui) override;

    // The scheme the lobby plays by: WA's built-in Intermediate at first, then
    // whatever built-in, scheme file or edited scheme the host chooses.
    [[nodiscard]] const game::MatchScheme& scheme() const { return scheme_; }

    // The lobby's scheme stepped through the built-ins `builtins` and `files`,
    // the player's scheme files: every player is sent the scheme and every
    // ready flag clears. The names of the files that couldn't be read, passed
    // over; nothing outside the lobby. In a WA compatibility lobby, WORMHEAD
    // rules from a file are dropped and take_scheme_notice() reports them. In
    // a WORMHEAD lobby, playable WORMHEAD rules are sent to every player with
    // WORMHEAD_RULES; unplayable ones keep the lobby's previous rules and
    // take_scheme_notice() reports them.
    [[nodiscard]] std::vector<std::string> step_scheme(const assets::BuiltinSchemes& builtins, match_setup::StepWay way,
                                                       std::span<const game::UserScheme> files, rmlui::UI& ui);
    // Notice from the last step_scheme() or set_scheme() when WORMHEAD rules
    // were ignored or couldn't be played online yet; none once taken.
    [[nodiscard]] std::optional<Toast::Words> take_scheme_notice();
    // One of the scheme's six quick options stepped in the lobby, going round
    // at the ends: every player is sent the option and every ready flag clears.
    // Nothing outside the lobby.
    void step_quick_option(match_setup::QuickOption option, match_setup::StepWay way, rmlui::UI& ui);
    // The lobby's scheme set to `scheme`, as after editing its rules or
    // weapons: every player is sent the scheme and every ready flag clears.
    // Nothing outside the lobby. In a WA compatibility lobby, any WORMHEAD
    // rules are dropped. In a WORMHEAD lobby, playable WORMHEAD rule changes
    // are sent with WORMHEAD_RULES; unplayable ones leave the lobby's scheme
    // unchanged and take_scheme_notice() reports them.
    void set_scheme(const game::MatchScheme& scheme, rmlui::UI& ui);
    // The host chose `map` from the Map library, in the lobby: every player is
    // sent its name and every ready flag clears, as WA.exe's host does as a map
    // is picked from its list, and START gives it the seed picked for it.
    // Nothing outside the lobby.
    void choose_library_map(const game::LibraryMap& map, rmlui::UI& ui);
    // The host made a map of its own in the lobby: a new random map, or the Map
    // editor's, with USE THIS MAP. Every player is sent `map`, data\current.thm
    // as WA.exe's host writes it (a generated map's header, or a colour map's
    // PNG; over 5120 bytes in pieces), and every ready flag clears, as WA.exe's
    // host does as its preview makes a map or its Map editor ends with OK; the
    // lobby keeps the oldest logic version that plays it. START gives it
    // `rolling_seed`, which a new random map leaves. The Map editor's map has
    // none, and the lobby keeps the seed it had, as WA.exe's editor leaves the
    // rolling seed alone: START gives that one, or the random bits START is
    // given when there is none. Nothing outside the lobby.
    void choose_own_map(const game::MapFile& map, std::optional<std::uint32_t> rolling_seed, rmlui::UI& ui);
    // The lobby's map: its name in the map library, empty for a map file or
    // with no game, and the seed picked for it as it was set, until the game
    // starts.
    [[nodiscard]] std::string map_name() const;

    // The last map file the host made in this game, kept through a pick from
    // the map library as WA.exe keeps data\current.thm: the Map editor opens
    // on it. None until the host makes one, and with no game.
    [[nodiscard]] std::optional<game::MapFile> own_map() const { return lobby_ ? own_map_ : std::nullopt; }

    [[nodiscard]] std::optional<std::uint32_t> map_seed() const { return lobby_ ? map_seed_ : std::nullopt; }

    // START THE GAME, once the lobby can start: every player is sent the
    // start, with the seed picked for the lobby's map as it was set, or the
    // machine's `random` bits for a map file without one; and the game takes nobody
    // more. Between rounds, START ROUND N on the end screen once every
    // player is back, with the seed the last round left, and on the
    // match-over screen back_to_lobby().
    void start(const std::filesystem::path& game_folder, std::uint32_t random, rmlui::UI& ui);
    // Back to the lobby, between rounds once every player is back (and on
    // the end screen, every player's game goes back between rounds): the
    // lobby again, with its players, teams, scheme and map, every team's
    // wins cleared, off the lists. The map gets a new seed, as open() picks
    // one.
    void back_to_lobby(const std::filesystem::path& game_folder, std::uint32_t random, rmlui::UI& ui);
    // Once a frame, at `now_ms`; `kept` while the menu keeps the game: its
    // Game tab is on the lobby or on Host a game while the game opens, or a
    // round of the game plays. The lobby page shows the lobby, but not while
    // a round plays. What a toast says of a game that didn't open, the frame
    // it fails, or else of the last player its lobby turned away that frame.
    [[nodiscard]] std::optional<Toast::Words> follow(rmlui::UI& ui, bool kept, std::uint64_t now_ms);

    // The round the game started, once its lobby hands it over, until it is
    // played (wormnet::HostedLobby::round()).
    [[nodiscard]] const wormnet::LobbyRound* round() const override { return lobby_ ? lobby_->round() : nullptr; }

    // Whether the lobby page shows the end screen or the match-over screen.
    [[nodiscard]] bool between_rounds() const override;

    // The round is played, its match's session gone: the lobby counts it
    // and opens the end screen or the match-over screen
    // (wormnet::HostedLobby::round_played). A round that didn't end took
    // the players' connections with it, and the game closes, as WA.exe's
    // host leaves it: what a toast says of it then.
    [[nodiscard]] std::optional<Toast::Words> round_played(const game::OnlineRoundEnd& end, rmlui::UI& ui) override;
    // The round can't be played on this machine, `reason` says why: it is
    // given back as one that didn't end, and the game closes. What a toast
    // says of it, why too.
    [[nodiscard]] std::optional<Toast::Words> round_refused(std::string&& reason, rmlui::UI& ui) override;

    // Whether a game is hosted, or a game closed is still being taken off
    // WormNET's list, which takes at most WormNET's time limit for a request.
    // A game on the local network is gone as it closes.
    [[nodiscard]] bool hosting() const { return lobby_ != nullptr || !closing_.empty(); }

    // Whether the hosted game is still reaching WormNAT2 or listing on WormNET
    // before the lobby opens, and whether it is open so its lobby shows.
    [[nodiscard]] bool opening() const;
    [[nodiscard]] bool opened() const;
    // Whether the active hosted game is a WORMHEAD lobby (non-empty WORMHEAD
    // rules), false in WA compatibility lobbies and when no lobby is active.
    [[nodiscard]] bool wormhead_lobby() const;

private:
    // Host a game for the place chosen.
    void show_choices(rmlui::UI& ui);
    // Where WormNET lists a game hosted directly: this machine's address
    // as WA.exe picks it, or empty for the one of its connection to WormNET.
    [[nodiscard]] std::string own_address() const;
    // Whether Add a bot adds one now: only a lobby of WORMHEAD rules has it.
    [[nodiscard]] BotPlace bot_place() const;
    // The game shown on the lobby page, and the values it shows.
    void show(rmlui::UI& ui);

    // The open team's name, its slot and its place on the Teams panel, while
    // it is in the lobby.
    struct OpenTeam {
        std::string name;
        std::size_t slot = 0;
        std::size_t place = 0;
    };

    [[nodiscard]] std::optional<OpenTeam> opened_team() const;
    void close();
    [[nodiscard]] std::optional<Toast::Words> fail_toast();
    // Logs each player the lobby turned away, and what a toast says of the
    // last.
    [[nodiscard]] std::optional<Toast::Words> tell_refused();
    // Where the game is, as the log tells it: "in #AnythingGoes", or "on
    // the local network".
    [[nodiscard]] std::string where() const;

    HostingOptions hosting_;
    // Kept where they are as the app moves: a lobby holds them.
    std::unique_ptr<GameSchemes> schemes_;
    HostPlace place_;
    // The fields as typed, the name none until it is, and the name's field
    // as it shows.
    std::optional<std::string> typed_name_;
    std::string name_field_;
    std::string password_;
    bool wormnat2_ = true;
    // Defaults to WA compatibility so hosted games stay byte-identical WA
    // 3.8.1 until WORMHEAD rules are chosen.
    bool wormhead_rules_ = false;
    // The game hosted, by its name, whether it opened with WORMHEAD rules, and
    // how many players its lobby takes.
    std::unique_ptr<wormnet::HostedLobby> lobby_;
    bool lobby_wormhead_ = false;
    std::string name_;
    // The bots in it, and the password it asks them for as it asks everyone.
    Bots bots_;
    std::optional<std::string> lobby_password_;
    // The lobby's scheme, kept here too so a user scheme file's name stays on
    // the host's screen and stepping through User\Schemes continues from it.
    game::MatchScheme scheme_;
    std::optional<Toast::Words> scheme_notice_;
    // The seed picked for the lobby's map as the host chose it.
    std::optional<std::uint32_t> map_seed_;
    // The last map file the host made in this game, as it made it.
    std::optional<game::MapFile> own_map_;
    // What Say holds.
    std::string line_;
    // The name of the team whose colour, worms and handicap show: a lobby
    // holds one team of a name. Its place on the Teams panel, as shown last.
    std::optional<std::string> open_team_;
    std::size_t open_place_ = 0;
    std::size_t most_players_ = 0;
    // Whether the log told the game is open, and the toast why it isn't.
    bool open_told_ = false;
    bool failure_told_ = false;
    std::optional<wormnet::HostedStatus> opening_shown_;
    // The app's milliseconds at the last frame.
    std::uint64_t now_ms_ = 0;
    rmlui::PageValues shown_;
    // Games closed, telling WormNET so.
    std::vector<std::unique_ptr<wormnet::HostedLobby>> closing_;
};

}  // namespace wh::app
