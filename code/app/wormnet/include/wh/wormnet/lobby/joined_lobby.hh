// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/tcp_stream.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/host.hh>
#include <wh/wormnet/lobby/lobby_round.hh>
#include <wh/wormnet/lobby/lobby_rows.hh>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::wormnet {

class RoundLink;

struct JoinedLobbyOptions {
    // Where the game takes its players, as the lists give it: an address as
    // "192.168.1.20", and the port.
    std::string address;
    std::uint16_t port = 0;
    // WA.exe's join. The nick and the password are text as typed, in UTF-8,
    // which the join sends in the code page WA.exe's hosts read. The game id
    // is the local network's (protocol::lan::GAME_ID) or the game's own on
    // WormNET.
    protocol::lobby::JoinOptions join;
};

// A game the player joins, and its lobby as the player sees it: a connection to
// the host, and WA.exe's join and lobby (protocol::lobby::Client) on it.
// update() carries the host's bytes to the lobby and the lobby's to the host,
// and runs the join's timeouts. Nothing waits. Once the host starts and the
// player is in, the round plays on the same connection, as WA.exe's does: the
// lobby hands it to the match (round()) and carries its bytes until it is
// played, then takes the connection back. Once the join ends, by the host's
// refusal, its close, the player's leaving or a round that didn't end, the
// connection closes as soon as what it holds went out.
class JoinedLobby {
public:
    // `schemes` must outlive the lobby. `now` is milliseconds on a steady
    // clock, here and below: the connection has 40 s from it to come up in.
    JoinedLobby(JoinedLobbyOptions&& options, const protocol::lobby::SchemeSource& schemes, std::int64_t now);
    JoinedLobby(JoinedLobbyOptions&& options, const protocol::lobby::SchemeSource&& schemes, std::int64_t now) = delete;

    JoinedLobby(const JoinedLobby&) = delete;
    JoinedLobby(JoinedLobby&&) = delete;
    JoinedLobby& operator=(const JoinedLobby&) = delete;
    JoinedLobby& operator=(JoinedLobby&&) = delete;
    ~JoinedLobby();

    // Once a frame.
    void update(std::int64_t now);

    // The player leaves: the host is told as WA.exe's players tell it, at
    // the next update().
    void leave();

    // The host asked for a password the join didn't give, and waits 30 s for
    // the player's: the join ends PASSWORD_TIMED_OUT then.
    [[nodiscard]] bool password_asked() const { return client_.password_asked(); }

    // When those 30 s run out, on update()'s clock, while they run.
    [[nodiscard]] std::optional<std::int64_t> password_deadline() const { return client_.password_deadline(); }

    // The password the player typed, in UTF-8, as WA.exe's join dialog's OK
    // sends it: the 30 s stop, and an empty one sends nothing, so the join
    // still asks. Nothing unless asked.
    void give_password(std::string_view text);

    // A password went, and the join waits for the host's answer.
    [[nodiscard]] bool password_sent() const { return client_.password_sent(); }

    // The player brings the team stored at `place` of its team file into
    // the lobby, as WA.exe's player does: false when it can't go now (not in
    // the lobby, a team on its way, no free slot, a team of its name there,
    // a place past the file's 256). The team is in once the host takes it.
    bool bring_team(std::size_t place, const protocol::lobby::StoredTeam& team);
    // The player takes its team in slot `slot` back out, as a click on it in
    // WA.exe's team list does: false when it isn't the player's, or the
    // player isn't in the lobby. It is out once the host takes it out.
    bool take_back_team(std::size_t slot);

    // A team brought and not in yet, and whether the host turned the last
    // one away (or another player's team of its name came first).
    [[nodiscard]] bool team_on_its_way() const { return client_.team_on_its_way(); }

    [[nodiscard]] bool team_refused() const { return client_.team_refused(); }

    // The player says `text`, typed in UTF-8, as WA.exe's player's chat box
    // does: a line to everyone, /me or /msg (protocol::lobby::chat_box_line),
    // or /afk or /away, which make the player away. True for those two.
    bool say(std::string_view text);

    // Away, the player is ready whenever the host is, until it types in the
    // chat box again (come_back).
    void come_back() { client_.come_back(); }

    [[nodiscard]] bool away() const { return client_.away(); }

    // The player's ready switch, and whether a press turns it over now: once
    // the host started, a press starts the game here too.
    bool press_ready() { return client_.press_ready(); }

    [[nodiscard]] bool ready_takes() const { return client_.can_press_ready(); }

    [[nodiscard]] bool own_ready() const { return client_.own_ready(); }

    // The host started, and waits for the player's ready.
    [[nodiscard]] bool start_pending() const { return client_.start_pending(); }

    // The round the host started, once the player is in it, until it is
    // played: the lobby takes none of the connection's bytes meanwhile, and
    // its link carries them. None otherwise.
    [[nodiscard]] const LobbyRound* round() const { return round_ ? &*round_ : nullptr; }

    // The round is played, and its session gone, which put the link back on
    // the lobby's channel: the lobby takes the connection back, with what
    // came for it during the round, and goes on to the end screen or the
    // match-over screen as `over` says; a round that didn't end ends the
    // join (End::ROUND_UNFINISHED). Nothing while no round plays.
    void round_played(const protocol::lobby::RoundOver& over, std::int64_t now);

    // The rounds played since the lobby, which the host's going back to it
    // forgets.
    [[nodiscard]] const PlayedRounds& played_rounds() const { return played_; }

    // How far the join came, and once it ended, why.
    [[nodiscard]] protocol::lobby::Step step() const { return client_.step(); }

    [[nodiscard]] protocol::lobby::End end() const { return client_.end(); }

    // Whether the connection ended: the join ended and what it said went
    // out, or the connection broke.
    [[nodiscard]] bool gone() const;

    // The lobby's players, from the host's row down, its teams in the
    // lobby's order and its chat lines, the oldest first: as the host sends
    // them, so none until the player is in.
    [[nodiscard]] std::vector<LobbyPlayer> players() const;
    [[nodiscard]] std::vector<LobbyTeamRow> teams() const;
    [[nodiscard]] std::vector<LobbyChatLine> chat() const;
    // The scheme the host plays: none until the player is in. The host's scheme
    // is the message that takes the join into the lobby (opcodes 13 and 31),
    // and WA.exe shows its join dialog until then, not the lobby.
    [[nodiscard]] std::optional<protocol::lobby::HostedScheme> scheme() const;

    // The WORMHEAD rules block the host plays by, as it is now: empty in a
    // game without them.
    [[nodiscard]] const std::vector<std::uint8_t>& wormhead_rules() const { return client_.wormhead_rules(); }

    // The map's name, the map library's, in UTF-8: none for a map file, and
    // none until the host named one.
    [[nodiscard]] std::string map_name() const;

private:
    // The round once the host started it and the player is in, its link on
    // the connection.
    void hand_over_round();

    // As the join sends them: the nick and the password in the wire's code
    // page.
    JoinedLobbyOptions options_;
    network::TcpStream connection_;
    protocol::lobby::Client client_;
    // While a round plays: its link, on the heap where the round's session
    // finds it, and the round.
    std::unique_ptr<RoundLink> link_;
    std::optional<LobbyRound> round_;
    PlayedRounds played_;
    bool connected_ = false;
    bool lost_ = false;
    bool closing_ = false;
};

}  // namespace wh::wormnet
