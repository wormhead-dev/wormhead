// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/lobby/lobby_refusal.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>
#include <wh/wormnet/lobby/lobby_start.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::wormnet {

class HostedRound;
class LeavingStreams;

struct HostedLobbyOptions {
    // The game as the lists show it. Whether they show it as one that asks
    // for a password is the lobby's to say: it asks when `lobby` has one.
    HostedGameOptions game;
    // The host's lobby. Its host's nick, the id a join must name, and
    // whether the game is on WormNET are the game's: the lobby sets them as
    // the game opens, so the lobby's first row names the host as the lists
    // do. Its password is text as typed, in UTF-8, which the lobby asks in
    // the code page WA.exe's players send it in.
    protocol::lobby::HostOptions lobby;
};

// A game the player hosts, and its lobby: the game (HostedGame), and once it is
// open, WA.exe's host lobby (protocol::lobby::Host) on the connections of the
// players who come. update() takes each player into a slot of the lobby,
// carries their bytes to the lobby and the lobby's to them, runs the lobby's
// pass every 10 ms as WA.exe's timer does, and lets a connection the lobby
// closed go once it has sent what it holds. Nothing waits. Once the host
// starts, the rounds play on the players' connections, as WA.exe's host plays
// them: the lobby hands each round to the match (round()) and carries its bytes
// until it is played, then takes the connections back for the end screen or the
// match-over screen, from which the host starts the next round or goes back to
// the lobby.
class HostedLobby {
public:
    // `schemes` must outlive the lobby. `now` is milliseconds on a steady
    // clock, here and below.
    HostedLobby(HostedLobbyOptions&& options, const protocol::lobby::SchemeSource& schemes, std::int64_t now);
    HostedLobby(HostedLobbyOptions&& options, const protocol::lobby::SchemeSource&& schemes, std::int64_t now) = delete;
    ~HostedLobby();

    HostedLobby(const HostedLobby&) = delete;
    HostedLobby(HostedLobby&&) = delete;
    HostedLobby& operator=(const HostedLobby&) = delete;
    HostedLobby& operator=(HostedLobby&&) = delete;

    // Once a frame.
    void update(std::int64_t now);

    // The host leaves: the lobby goes, every player's connection closes with
    // nothing sent, as WA.exe's do, and the game closes, a round that plays
    // and its links too. update() carries the word to WormNET on until the
    // game's telling_wormnet() is false.
    void close();

    [[nodiscard]] const HostedGame& game() const { return game_; }

    // The host's lobby, from the frame the game opens until the host leaves:
    // its players, teams and chat, and the host's own changes, which go out
    // at the next update(). None before and after.
    [[nodiscard]] protocol::lobby::Host* lobby() { return lobby_ ? &lobby_.value() : nullptr; }

    [[nodiscard]] const protocol::lobby::Host* lobby() const { return lobby_ ? &lobby_.value() : nullptr; }

    // The lobby's players, from the host's row down: none before the game
    // opens and after the host leaves.
    [[nodiscard]] std::vector<LobbyPlayer> players() const;
    // Its teams, in the order of its slots, and its chat lines, the oldest
    // first: none before the game opens and after the host leaves.
    [[nodiscard]] std::vector<LobbyTeamRow> teams() const;
    [[nodiscard]] std::vector<LobbyChatLine> chat() const;
    // The players its lobby turned away since the last call, the first
    // first: none before the game opens and after the host leaves.
    [[nodiscard]] std::vector<LobbyRefusal> take_refused();
    // The scheme and the map the lobby plays: its own while the game is
    // open, and the ones it opens on before and after. The map's name is
    // the map library's, in UTF-8: none for a map file.
    [[nodiscard]] const protocol::lobby::HostedScheme& scheme() const;
    [[nodiscard]] std::string map_name() const;

    // Updates the lobby's WORMHEAD rules while open in the lobby stage,
    // clearing ready flags and sending the new rules to joined players. False
    // before the game opens, after close, outside the lobby stage, when the
    // scheme is locked, for a WA compatibility lobby, or for empty or
    // oversized rules.
    bool set_wormhead_rules(std::vector<std::uint8_t> rules);

    // The host says `text`, typed in UTF-8, to every player, as the host's
    // chat box sends a line: from the nick its row shows. Nothing before the
    // game opens and after the host leaves.
    void say(std::string_view text);

    // The host brings its saved team `team`, at `place` in its team file,
    // into the lobby, as WA.exe's host brings a team of its own: into the
    // first free slot, and every player is told. Its place in teams(); none
    // when the lobby is full or holds a team of the name, for a computer
    // team, and when the game is not open or it started.
    [[nodiscard]] std::optional<std::size_t> bring_team(std::size_t place, const protocol::lobby::StoredTeam& team);
    // The host steps the colour, the worms or the handicap of the team in
    // slot `slot`, any player's, a step up (1) or down (-1), as WA.exe's host
    // steps them, and every player is told: the colour and the handicap go
    // round, the worms stay at their ends. False when nothing changed: no
    // team is in the slot, the worms are at an end, or the game is not open
    // or it started.
    bool step_colour(std::size_t slot, std::int32_t step);
    bool step_worms(std::size_t slot, std::int32_t step);
    bool step_handicap(std::size_t slot, std::int32_t step);
    // The team in slot `slot` out of the lobby, as WA.exe's host may take any
    // team out, and every player is told. False when no team is in the slot,
    // or the game is not open or it started.
    bool take_out_team(std::size_t slot);
    // The player `nick` (UTF-8) sent away, as WA.exe's host sends one away with
    // a double click on its row: every ready flag cleared, and the player told
    // the game closed and its connection closed; the others see it leave as any
    // player does. False for the host itself, a nick no player in the lobby
    // has, and when the game is not open, a round plays or the match is over.
    bool kick(std::string_view nick);

    // The host's ready switch: the host's ready flag turns over and every
    // player is told, once a team is in the game, in the lobby and on the
    // end screen. False when it does nothing: no team is in, the game is
    // not open, a round plays or the match is over.
    bool press_ready();

    [[nodiscard]] bool ready_takes() const { return lobby_ && lobby_->can_press_ready(); }

    // The host's START as the lobby stands; nothing starts before the game
    // opens, once it started and after the host leaves.
    [[nodiscard]] LobbyStart start_state() const;
    // START, when start_state() says it starts: every player is sent the start
    // with `seed`, the seed the map was given, and the game takes nobody
    // more and is taken off the lists. The round is handed over once every
    // player's connection has sent what it holds (round()). False when it
    // can't start.
    bool start(std::uint32_t seed);

    // Whether a round the host started plays, or waits to be handed over.
    [[nodiscard]] bool started() const { return lobby_ && lobby_->started(); }

    // The round the host started, until it is played: handed over once every
    // player's connection has sent what it holds, as WA.exe's timer 3 looks
    // every 100 ms, or after 60 s of looks. The bytes that came meanwhile are
    // the round's. Its links are the players' connections, in the order of
    // their rows from row 1, and the lobby takes none of their bytes while it
    // plays. None otherwise.
    [[nodiscard]] const LobbyRound* round() const;

    // The round is played, and its session gone, which put the links back on
    // the lobby's channel: the lobby takes each connection back, with what came
    // for it during the round, and opens the end screen or the match-over
    // screen as `over` says, calling the players back every 2 s; a round that
    // didn't end closes every connection. `rolling_seed` is the seed the round
    // left, which the next round starts with. Nothing while no round plays.
    void round_played(const protocol::lobby::RoundOver& over, std::uint32_t rolling_seed, std::int64_t now);

    // The rounds played since the lobby, which going back to it, or the
    // game closing, forgets.
    [[nodiscard]] const PlayedRounds& played_rounds() const { return played_; }

    // Which of the host's screens is up: LOBBY before the game opens and
    // after the host leaves.
    [[nodiscard]] protocol::lobby::HostStage stage() const {
        return lobby_ ? lobby_->stage() : protocol::lobby::HostStage::LOBBY;
    }

    // Between rounds: every player is back from the round.
    [[nodiscard]] bool everyone_back() const { return lobby_ && lobby_->everyone_back(); }

    // The end screen's start takes a press: every player is back and ready,
    // or the host plays alone.
    [[nodiscard]] bool can_start_next_round() const { return lobby_ && lobby_->can_start_next_round(); }

    // The end screen shows its start and the host's ready switch: enough
    // allied groups have a team in for the next round.
    [[nodiscard]] bool next_round_shows() const { return lobby_ && lobby_->next_round_shows(); }

    // The end screen's start, when it takes a press: the next round, with
    // the seed the last one left, handed over as the first was. False when
    // it can't start.
    bool start_next_round();

    // The back-to-lobby button of the end screen or of the match-over
    // screen, once every player is back (and in the end screen, every
    // player's game is new enough): the lobby again, with its players,
    // teams, scheme and map, every team's wins cleared. False when it can't
    // go back. Nobody new joins: the game stays off the lists.
    [[nodiscard]] bool can_go_back_to_lobby() const { return lobby_ && lobby_->can_go_back_to_lobby(); }

    // On the end screen, the players whose game is too old to go back to
    // the lobby between rounds, which keep it from going: their nicks.
    [[nodiscard]] std::vector<std::string> too_old_to_go_back() const;

    bool back_to_lobby();

private:
    void open_lobby();
    void take_players(protocol::lobby::Host& host);
    void read_players(protocol::lobby::Host& host);
    void send_outgoing(protocol::lobby::Host& host);
    void pass(protocol::lobby::Host& host, std::int64_t now);
    // Timer 4 between rounds: the players called back from the round.
    void call_back(protocol::lobby::Host& host, std::int64_t now);
    void let_closed_go(protocol::lobby::Host& host, std::int64_t now);
    void lose_player(protocol::lobby::Host& host, std::size_t slot);

    const protocol::lobby::SchemeSource* schemes_;
    // The game's, and the lobby's until it opens.
    HostedLobbyOptions options_;
    HostedGame game_;
    std::optional<protocol::lobby::Host> lobby_;
    // Each slot's player's connection.
    std::array<std::optional<network::TcpStream>, protocol::lobby::HOST_SLOTS> players_;
    // Connections the lobby closed, sending what they hold before they end.
    std::unique_ptr<LeavingStreams> leaving_;
    std::int64_t next_pass_ = 0;
    // Timer 4's next call back, between rounds.
    std::int64_t next_call_ = 0;
    std::unique_ptr<HostedRound> round_;
    PlayedRounds played_;
};

}  // namespace wh::wormnet
