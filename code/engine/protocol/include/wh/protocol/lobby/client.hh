// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- a player joining a WA.exe 3.8.1 host and sitting in
// its lobby: the join dialog and the client lobby as one machine with no
// sockets and no clock. The caller opens the TCP connection, tells the client
// when it is up, feeds it the bytes that arrive and the time, and sends what
// take_outgoing() returns. Once a round the host started has been played
// (round_played), the client is WA.exe's end screen or match-over screen on
// the same connection until the next round starts or the host's lobby comes
// back (docs/design/lobby/after-the-round.md).
//
// What the client does not do: answer a host's CD challenge (opcode 34, which
// a 3.8.1 host sends only to builds older than version 1), load the map a host
// sends (it keeps the map's name or file, and a complete transfer is taken as
// a ready map), play the rounds the host starts, or run WA.exe's away pass,
// which runs as the screen's drawing surfaces are rebuilt: after a match, a
// lost display device or a return to windowed display. After a match it finds
// the player ready, as every round starts with it and nothing clears it before
// round_played, so it sends nothing there.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/round_over.hh>
#include <wh/protocol/lobby/version_info.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::lobby {

// Milliseconds on any steady clock the caller keeps.
using Milliseconds = std::int64_t;

// The join dialog gives up when the connection is not up after 40 s (the
// dialog's countdown), or when the host says nothing for 44 s once it is.
inline constexpr Milliseconds CONNECT_TIMEOUT = 40000;
inline constexpr Milliseconds ANSWER_TIMEOUT = 44000;
// The same countdown gives the player 30 s for a password the host asks for
// (opcode 7).
inline constexpr Milliseconds PASSWORD_TIMEOUT = 30000;

using SchemeBody = std::array<std::uint8_t, SCHEME_BODY_SIZE>;

// The schemes WA.exe keeps on disk and in its resources, which wh-protocol
// does not read: the caller supplies them.
class SchemeSource {
public:
    SchemeSource() = default;
    SchemeSource(const SchemeSource&) = delete;
    SchemeSource& operator=(const SchemeSource&) = delete;
    SchemeSource(SchemeSource&&) = delete;
    SchemeSource& operator=(SchemeSource&&) = delete;
    virtual ~SchemeSource() = default;

    // A built-in scheme's body, nothing for an index WA.exe has none for.
    [[nodiscard]] virtual std::optional<SchemeBody> builtin(std::int32_t index) const = 0;
    // The extended options' defaults.
    [[nodiscard]] virtual std::array<std::uint8_t, SCHEME_EXTENDED_SIZE> default_extended() const = 0;
    // WA.exe's check of the extended options on a whole body.
    [[nodiscard]] virtual bool extended_valid(const SchemeBody& body) const = 0;
};

struct JoinOptions {
    std::string nick;
    // The WormNET game's id, as text (WA.exe formats it "%d").
    std::string game_id;
    // Sent at once when the host asks for one; without it the player is
    // asked (Client::password_asked).
    std::optional<std::string> password;
    std::uint8_t flag = 1;
    VersionInfo version;
    // Seeds rand() for the join request's numbers.
    std::uint32_t seed = 0;
    // WORMHEAD's own: whether this player can play the WORMHEAD rules a game
    // greets it with (WORMHEAD_GREETING); none plays any.
    std::function<bool(std::span<const std::uint8_t>)> plays_wormhead_rules{};
};

enum class Step : std::uint8_t {
    CONNECTING,  // waiting for connected()
    JOINING,     // the join dialog
    LOBBY,
    END_SCREEN,  // between two rounds of a match
    MATCH_OVER,  // after the match's last round
    ENDED,       // see end()
};

enum class End : std::uint8_t {
    NONE,
    LEFT,               // leave()
    TIMED_OUT,          // NET_GAMEFINDFAIL
    CONNECTION_LOST,
    PASSWORD_TIMED_OUT, // the host asked for a password, and none went within 30 s (NET_GAMEFINDFAIL)
    WRONG_PASSWORD,     // NET_NEW5
    NICK_REFUSED,       // NET_PLAYERNAMENOTVALID
    GAME_FULL,          // FAILED_TEAM
    WRONG_GAME_ID,      // BAD_GAMEID
    WRONG_PROTOCOL,     // BAD_PROTO
    UNSUPPORTED_HOST,   // a CD challenge
    INVALID_DATA,       // INVALID_DATA
    GAME_CLOSED,        // the host closed the game (opcode 27)
    START_REFUSED,      // a start the client cannot take (WA.exe leaves)
    STARTED,            // the host started and this player is in
    ROUND_UNFINISHED,   // the round played did not end (end state 0 or 1): WA.exe leaves
    QUIT_TAKEN,         // the host took this player's quit between rounds (opcode 41)
    UNPLAYABLE_RULES,   // WORMHEAD's own: the game's WORMHEAD rules are ones this player cannot play
};

// The map the host chose, as the match's start reads it: a map of the map
// library by name (opcode 32: its name, and the byte after it, which the
// client keeps), else the map file the host sent last (opcode 33, or the
// pieces of opcode 43), which WA.exe keeps as data\current.thm. The largest
// map file the client keeps. WA.exe writes each piece of opcode 43 at its
// offset in data\temp.thm, however far into the file; the library holds the
// file in memory, so a larger one is only noted (HostMap::oversized).
inline constexpr std::size_t MAX_MAP_FILE = std::size_t{16} << 20;

struct HostMap {
    std::string name;  // empty for a map file
    bool flag = false;
    std::vector<std::uint8_t> file;
    // The pieces made a file past max_map_file: WA.exe has it, `file` is
    // empty.
    bool oversized = false;

    friend bool operator==(const HostMap&, const HostMap&) = default;
};

struct LobbyTeam {
    std::size_t slot = 0;
    TeamData data{};
};

class Client {
public:
    // `now` starts the 40 s the connection has to come up in. The client
    // keeps `schemes`, which must outlive it.
    Client(JoinOptions options, const SchemeSource& schemes, Milliseconds now);
    Client(JoinOptions options, const SchemeSource&& schemes, Milliseconds now) = delete;

    // The connection is up: the join request goes out.
    void connected(Milliseconds now);
    // The connection did not come up: the join ends as the countdown would
    // (NET_GAMEFINDFAIL).
    void connect_failed();
    // Bytes from the host, in any chunking.
    void received(std::span<const std::uint8_t> bytes, Milliseconds now);
    // The clock moved: the join dialog's timeouts.
    void tick(Milliseconds now);
    void connection_lost();
    // Leaves the game; between rounds the end screen first tells the host
    // (QUITTING).
    void leave();

    // The ready button. False when it does nothing: the map is not ready, no
    // team is in the game, or the last press is not echoed yet. In the end
    // screen it waits for every present row to be back from the round instead
    // of the map and the team; the match-over screen has none.
    bool press_ready();
    [[nodiscard]] bool can_press_ready() const;

    // Brings the team stored at `place` of the player's store into the lobby:
    // false when it cannot go (not in the lobby, a team on its way, no free
    // slot, a team of that name there, or past the old builds' 18 worms). The
    // team is in once the host echoes it; TEAM_REFUSED or another player's
    // team of that name first gives it up.
    bool bring_team(std::uint8_t place, const StoredTeam& team);
    // Takes the team in `slot` back out of the lobby, as a click on it in the
    // game's team list does: false when it is not the player's own, or the
    // player is not in the lobby. It is out once the host echoes the removal.
    bool take_back_team(std::size_t slot);

    // A team brought and not yet echoed or refused.
    [[nodiscard]] bool team_on_its_way() const { return team_pending_ >= 0; }

    // The host asked for a password the join held none of (opcode 7), and the
    // join waits for the player's: 30 s, and then it ends PASSWORD_TIMED_OUT.
    // Until give_password sends one, or the join is over.
    [[nodiscard]] bool password_asked() const { return password_asked_ && step_ == Step::JOINING; }

    // When the join ends unless a password went, while its countdown runs,
    // which WA.exe's join dialog shows.
    [[nodiscard]] std::optional<Milliseconds> password_deadline() const;

    // The join dialog's OK on the password the player typed: the countdown
    // stops, and a password not empty goes to the host, its first 16 bytes,
    // kept for the host's next ask. The join then waits for the host's answer
    // with no countdown. An empty one sends nothing, and the ask stays, with
    // no countdown either. Nothing unless asked.
    void give_password(std::string_view password);

    // A password went, the player's or the one held, and the join waits for
    // the host's answer: WA.exe's join dialog then says it is sending it
    // (NET_SENDING_PASSWORD). Until the host takes the player in, or the
    // join is over.
    [[nodiscard]] bool password_sent() const { return password_sent_ && step_ == Step::JOINING; }

    // The host refused the last team brought, or another player's of that
    // name came first; cleared by the next bring_team.
    [[nodiscard]] bool team_refused() const { return team_refused_; }

    // The chat box sends `line`, a chat message's "TYPE:FROM:TO:TEXT"
    // (chat_box_line), to the host, and shows it with the lines the host
    // relays: in the lobby, on the end screen and on the match-over screen,
    // and nowhere else.
    void say(std::string_view line);

    // The chat box's /afk and /away: the player is away, which only this side
    // knows. Away, it turns its ready on by itself while the host's row is
    // ready and the map is in. It does so at once, as the host turns ready,
    // and as a map sent finishes. A map's last piece first takes the player's
    // ready back here, telling no one. The host sees only the ready, and none
    // while the player's is on already. Where say() sends alone.
    void go_away();

    // The player typed in the chat box, which ends away. Its ready stays as it
    // is.
    void come_back() { away_ = false; }

    [[nodiscard]] bool away() const { return away_; }

    // Framed bytes for the host, in order.
    [[nodiscard]] std::vector<std::uint8_t> take_outgoing();
    // Once the host started (End::STARTED): the connection's stream as the
    // start message left it, with whatever came after it, for the round's
    // session (WA.exe plays the match on the lobby's connection,
    // wh::protocol::session::StreamLink). The client has ended and takes no
    // more bytes until round_played.
    [[nodiscard]] framing::Receiver hand_over();
    // The round handed over has been played: the connection's stream back
    // from the round's session (wh::protocol::session::StreamLink::take_receiver),
    // on the lobby's channel again, and how the round ended. The end screen
    // or the match-over screen opens and reports the round's winner (opcode
    // 49 or 45); an unfinished round ends the client. After a later round
    // the end screen clears every ready flag. Nothing unless the client has
    // ended STARTED.
    void round_played(framing::Receiver stream, const RoundOver& over, Milliseconds now);

    // The last start the client took (End::STARTED) came in the end screen:
    // the match's next round, not a new match's first.
    [[nodiscard]] bool next_round() const { return next_round_; }

    // Every present row is back from the round (row +117).
    [[nodiscard]] bool everyone_back() const;

    [[nodiscard]] Step step() const { return step_; }

    // The host's scheme took the join into its lobby, whatever the step has
    // been since.
    [[nodiscard]] bool admitted() const { return admitted_; }

    [[nodiscard]] End end() const { return end_; }

    // The logic version the lobby runs at: ours until the host accepts, then
    // the host's.
    [[nodiscard]] std::int32_t version() const { return version_; }

    [[nodiscard]] std::int32_t own_row() const { return own_row_; }

    [[nodiscard]] const std::array<PlayerRow, PLAYER_ROWS>& rows() const { return rows_; }

    [[nodiscard]] std::size_t player_count() const;
    [[nodiscard]] std::vector<LobbyTeam> teams() const;
    [[nodiscard]] bool own_ready() const;

    [[nodiscard]] const SchemeBody& scheme() const { return scheme_; }

    // The built-in whose name the lobby shows for the scheme (what WA.exe
    // names it), -1 for the host's own.
    [[nodiscard]] std::int32_t scheme_builtin() const { return scheme_builtin_; }

    [[nodiscard]] bool scheme_modified() const { return scheme_modified_; }

    // False after a scheme WA.exe refuses: the host cannot start for us.
    [[nodiscard]] bool scheme_valid() const { return scheme_valid_; }

    [[nodiscard]] bool map_ready() const { return map_ready_; }

    [[nodiscard]] const HostMap& map() const { return map_; }

    // The map file's length and how much of it came, while it comes.
    struct Download {
        std::int32_t total = 0;
        std::int32_t received = 0;
    };

    [[nodiscard]] std::optional<Download> download() const;

    // The host started and waits for this player's ready button.
    [[nodiscard]] bool start_pending() const { return start_pending_; }

    [[nodiscard]] const std::optional<StartGame>& start() const { return start_; }

    // The chat lines the host relayed, oldest first (the last 100).
    [[nodiscard]] const std::deque<ChatLine>& chat() const { return chat_; }

    // WORMHEAD's own: the WORMHEAD rules the host greeted this player with
    // (WORMHEAD_GREETING, answered at once unless the player cannot play
    // them), none from a host WA.exe runs or a game without them.
    [[nodiscard]] const std::vector<std::uint8_t>& wormhead_rules() const { return wormhead_rules_; }

    // WORMHEAD's own (rejoin.hh): this player's seat in the round, its row
    // and the token the host gave it before the round's START (WORMHEAD_SEAT);
    // none from a host that gave none.
    [[nodiscard]] std::optional<Seat> seat() const;

private:
    // The join dialog's progress.
    enum class Joining : std::uint8_t {
        REQUEST_SENT = 2,
        INFO_SENT = 5,
        LIST_TAKEN = 6,
    };

    // The join dialog's one countdown: the host's answer once the request
    // went, 30 s for a password asked, or none once a password went.
    enum class Countdown : std::uint8_t {
        ANSWER,
        PASSWORD,
        NONE,
    };

    void send(std::span<const std::uint8_t> message);
    void send_password(std::string_view password);
    void finish(End end);
    // The messages the stream holds, in order, as far as the step takes them.
    void drain(Milliseconds now);
    void join_message(std::span<const std::uint8_t> message);
    void lobby_message(std::span<const std::uint8_t> message);
    void base_message(std::span<const std::uint8_t> message, Opcode opcode);
    void end_screen_message(std::span<const std::uint8_t> message);
    void match_over_message(std::span<const std::uint8_t> message);
    void take_return_call();
    void take_returned_rows(std::span<const std::uint8_t> message);
    void back_to_lobby();
    void forget_brought_team();

    void accept(std::span<const std::uint8_t> message);
    void take_wormhead_greeting(std::span<const std::uint8_t> message);
    void take_join_list(std::span<const std::uint8_t> message);
    void take_lobby_list(std::span<const std::uint8_t> message);
    void set_player_list(const PlayerList& list);
    void take_team(std::span<const std::uint8_t> message);
    void take_join_scheme(std::span<const std::uint8_t> message);
    void take_lobby_scheme(std::span<const std::uint8_t> message);
    void take_builtin(std::span<const std::uint8_t> message);
    void load_builtin(std::int32_t index);
    void take_player_joined(std::span<const std::uint8_t> message);
    void take_team_removed(std::span<const std::uint8_t> message);
    void take_option(std::span<const std::uint8_t> message, std::size_t offset);
    void take_named_map(std::span<const std::uint8_t> message);
    void take_map_file(std::span<const std::uint8_t> message);
    void take_colour(std::span<const std::uint8_t> message, bool group);
    void take_handicap(std::span<const std::uint8_t> message);
    void take_worms(std::span<const std::uint8_t> message);
    void take_player_left(std::span<const std::uint8_t> message);
    void take_team_added(std::span<const std::uint8_t> message);
    void take_ready(std::span<const std::uint8_t> message);
    void take_start(std::span<const std::uint8_t> message);
    void take_map_chunk(std::span<const std::uint8_t> message);
    void take_chat(std::span<const std::uint8_t> message);
    void remember_chat(ChatLine&& line);

    void set_own_ready(bool ready);
    void clear_ready();
    void send_not_ready();
    void send_ready();
    void ready_if_away();
    void clear_row(std::size_t row);
    [[nodiscard]] VersionRecord host_record() const;
    [[nodiscard]] std::size_t worm_total() const;
    [[nodiscard]] bool owner_allowed(std::int32_t owner) const;
    [[nodiscard]] std::size_t active_teams() const;
    void copy_scheme(std::span<const std::uint8_t> bytes, std::size_t count);
    void default_extended();

    JoinOptions options_;
    const SchemeSource* schemes_;
    framing::Receiver receiver_{framing::Channel::LOBBY};
    std::vector<std::uint8_t> outgoing_;

    Step step_ = Step::CONNECTING;
    End end_ = End::NONE;
    Joining joining_ = Joining::REQUEST_SENT;
    Milliseconds started_at_;
    Milliseconds last_answer_ = 0;
    Countdown countdown_ = Countdown::ANSWER;
    bool password_asked_ = false;
    bool password_sent_ = false;
    Milliseconds asked_at_ = 0;

    std::int32_t version_ = LOGIC_VERSION;
    // The host's blob says it is a build whose extended options stop at 101
    // bytes (its tag 0 is 1026 to 1049).
    bool short_extended_ = false;
    std::int32_t own_row_ = 0;
    std::array<PlayerRow, PLAYER_ROWS> rows_{};
    std::array<TeamData, TEAM_SLOTS> teams_{};

    SchemeBody scheme_{};
    std::int32_t scheme_builtin_ = -1;
    bool scheme_modified_ = false;
    bool admitted_ = false;
    bool scheme_valid_ = true;

    bool map_ready_ = true;
    HostMap map_;
    // data\temp.thm, the file the pieces of opcode 43 are written into.
    std::vector<std::uint8_t> download_;
    // A piece ended past max_map_file: the pieces are no longer kept.
    bool download_oversized_ = false;
    std::int32_t download_total_ = 0;
    std::int32_t download_received_ = -1;
    bool ready_sent_ = false;
    // The store place of the team brought, until it is echoed or refused (the
    // client keeps it), and its name.
    std::int32_t team_pending_ = -1;
    std::string team_pending_name_;
    bool team_refused_ = false;
    bool start_pending_ = false;
    bool away_ = false;
    bool next_round_ = false;
    std::optional<StartGame> start_;
    std::deque<ChatLine> chat_;
    std::vector<std::uint8_t> wormhead_rules_;
    std::optional<std::uint32_t> seat_token_;
};

}  // namespace wh::protocol::lobby
