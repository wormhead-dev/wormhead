// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- a WA.exe 3.8.1 host's lobby: players joining, their
// lobby messages and their leaving, as one machine with no sockets and no
// clock, as Client is for the other side. The caller listens, gives each
// connection a slot (accept), feeds it the bytes that arrive, sends what
// take_outgoing(slot) returns and closes a slot the host closes (closing); it
// runs the pass every 10 ms. The host lobby is specified in
// docs/design/lobby/hosting.md.
//
// The host's own changes are calls: its teams brought and taken out, a player
// sent away, the teams' colour, handicap and worms, the options, the scheme,
// the map, its chat lines. The start button (start_plan, start) starts the
// round: once every connection has sent what it holds (at most at most 60 s),
// the caller plays it on the slots' streams (hand_over).
//
// Once the round is played (take_back, round_played) the host is WA.exe's end
// screen or match-over screen on the same connections (the stages END_SCREEN
// and MATCH_OVER, docs/design/lobby/hosting.md "After the round"): it calls
// the players back (return_call every 2 s), takes them back (RETURNED), lets
// the ones who left go once everyone is back, and starts the next round
// (start_next_round) or goes back to its lobby (back_to_lobby). An unfinished
// round, or the host leaving between rounds (end_game), closes every
// connection.
//
// What the host does not do: answer a build older than logic version 59 (the
// CD challenge, opcode 34, and the worm-selection lock those builds need):
// such a join is closed, and with it everything the lobby does for those
// builds (the scheme options their chat lines set; the worm-selection lock,
// opcode 24). It hosts no ranked WormNET game (a ranked game of two players
// with a team each), keeps no log file and sends none of the "SYS::ALL" notes
// on the host's extra options or on the version the game plays, plays none of
// those extra options (BattyRope, 150% speed and the rest) and brings no
// computer teams. A build of 59-61 that joins with a password takes no more
// than 18 worms in WA.exe (the one-worm teams); the host treats it as the
// newer builds that do.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/client.hh>
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/version_info.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::lobby {

// The host's connections.
inline constexpr std::size_t HOST_SLOTS = 6;
// The rows a lobby fills: the host's and one for each slot (a player takes the
// first free of rows 0-6).
inline constexpr std::size_t LOBBY_ROWS = 7;
// The oldest client the host answers.
inline constexpr std::int32_t OLDEST_CLIENT_VERSION = 59;
// How long a player greeted with a game's WORMHEAD rules has to answer.
inline constexpr Milliseconds GREETING_TIMEOUT = 5000;
// How long a player's game may give no answer to a change of the game's
// WORMHEAD rules before the host is told that it has not: an answer comes by
// itself, as soon as the change arrives.
inline constexpr Milliseconds RULES_ANSWER_GRACE = 2000;
// A map file over this many bytes goes in pieces of this many (opcode 43, the
// map pieces).
inline constexpr std::size_t MAP_PIECE_SIZE = 5120;

// What the host chose to play on: a map of the map library by name (opcode 32:
// the 33 bytes of its name and the byte after it), or a map file
// (data\current.thm) with the oldest logic version that can play it (a
// version, or -2 or -4 for two kinds older builds take from 43 and 322). A
// player who cannot take the file gets `fallback` instead: the map WA.exe
// carries for this, nothing when the caller has none.
struct HostedMap {
    std::optional<MapBytes> named;
    std::vector<std::uint8_t> file;
    std::int32_t oldest_version = -1;
    std::vector<std::uint8_t> fallback;
};

// The scheme the host plays: the built-in it was loaded from (-1 for none),
// whether it was changed since, its body, and the oldest logic version that
// can play it (a version, or -2 or -4 as for a map).
struct HostedScheme {
    std::int32_t builtin = -1;
    bool modified = false;
    SchemeBody body{};
    std::int32_t oldest_version = -7;
};

struct HostOptions {
    // Row 0: the nick (16 bytes kept), the version blob made from `version`,
    // the flag and the league byte (on WormNET, the host's rank).
    std::string nick;
    VersionInfo version;
    std::int32_t flag = 1;
    std::uint8_t league_byte = 0;
    // The game id a join must name: "extern" on a LAN, the game's WormNET id
    // on WormNET, where a join that names none is refused too.
    std::string game_id{"extern"};
    bool wormnet = false;
    // Asked of every joining player.
    std::optional<std::string> password;
    // The most players, the host's row included.
    std::size_t max_players = LOBBY_ROWS;
    // The worms a joining player's team gets (0 or -1 give 3).
    std::int32_t team_worms = 3;
    HostedScheme scheme;
    HostedMap map;
    // A scheme fixed for the game (a ranked game's): the options and the
    // scheme do not change.
    bool scheme_locked = false;
    // WORMHEAD's own: the game's WORMHEAD rules (wh::assets' rules block),
    // none for a game WA.exe plays. A game with rules greets every joining
    // player with them (WORMHEAD_GREETING) before it asks for the password or
    // accepts it; wormhead answers (WORMHEAD_ANSWER), and a player that does
    // not within GREETING_TIMEOUT is refused as WA.exe refuses a build
    // it cannot talk to (WRONG_PROTOCOL) and its slot closed.
    std::vector<std::uint8_t> wormhead_rules{};
};

// A player who cannot play what the host chose: the map, the scheme, or both.
struct BlockedRow {
    std::size_t row = 0;
    bool map = false;
    bool scheme = false;
};

// What the lobby's start check says of the lobby's players.
enum class Readiness : std::int32_t {
    HOST_ALONE_UNREADY = -1,  // the host is alone and not ready
    CANNOT_START = 0,
    EVERYONE_READY = 1,
};

// What the start button decides.
struct StartPlan {
    Readiness readiness = Readiness::CANNOT_START;
    // The logic version the game plays: the players' oldest, the host's 500 at
    // most, as WA.exe's table of versions takes it; 79 for 80-83 when the
    // scheme has the laser sight.
    std::int32_t logic_version = 0;
    // The players who cannot play the map or the scheme.
    std::vector<BlockedRow> blocked;
    // A player of logic version 80 (3.6.28.22) together with an older one:
    // WA.exe refuses the start.
    bool version_conflict = false;

    [[nodiscard]] bool can_start() const {
        return readiness != Readiness::CANNOT_START && blocked.empty() && !version_conflict;
    }
};

// Which of the host's screens is up.
enum class HostStage : std::uint8_t {
    LOBBY,       // the host screen: players join, the start button
    PLAYING,     // a round started: the slots' streams are the round's
    END_SCREEN,  // between rounds (the screen stays after a later round)
    MATCH_OVER,  // the match is over
    ENDED,       // every connection closed: the game is over
};

// Why the host turned a joining player away, by the answer it sent.
enum class Refusal : std::uint8_t {
    GAME_FULL,         // GAME_FULL
    WRONG_GAME_ID,     // WRONG_GAME_ID, then GAME_FULL: the join named another game
    NICK_NOT_VALID,    // NICK_REFUSED: the join named no nick, or one with a letter the host refuses
    NICK_TAKEN,        // NICK_REFUSED: a player in the lobby, the host too, has the nick
    PLAYER_NOT_VALID,  // NICK_REFUSED: the player info names another nick, a flag out of range or no league
    WRONG_PASSWORD,    // WRONG_PASSWORD
    TOO_OLD,           // closed with nothing sent: a build older than OLDEST_CLIENT_VERSION
};

// A player the host turned away: the nick the join named, in the game's code
// page, and the address the slot was accepted with. The nick is none when
// the join named none, or one the host would refuse (nick_allowed): a
// refused nick is remote text, control letters and all, so it isn't kept.
struct RefusedPlayer {
    std::string nick;
    std::uint32_t address = 0;
    Refusal refusal = Refusal::GAME_FULL;

    friend bool operator==(const RefusedPlayer&, const RefusedPlayer&) = default;
};

// Where a slot's connection is.
enum class SlotStep : std::uint8_t {
    FREE,      // no connection
    JOINING,   // waiting for a join request
    GREETED,   // WORMHEAD's own: WORMHEAD_GREETING sent, waiting for its answer
    PASSWORD,  // PASSWORD_REQUIRED sent
    ACCEPTED,  // ACCEPTED sent, waiting for the player info
    LOBBY,     // in the lobby
    CLOSED,    // the host closed it: the caller closes the socket
};

class Host {
public:
    // The host keeps `schemes`, which must outlive it.
    Host(HostOptions options, const SchemeSource& schemes);
    Host(HostOptions options, const SchemeSource&& schemes) = delete;

    // A connection came in: the slot it takes, or nothing when every slot has
    // one (the listener's accept refuses it) or the lobby is not up (the start
    // closes the listener). The peer's IPv4 address as the socket's address
    // holds it (getpeername's sin_addr) goes into the player's version blob.
    std::optional<std::size_t> accept(std::uint32_t address);
    // Bytes from a slot's connection, in any chunking.
    void received(std::size_t slot, std::span<const std::uint8_t> bytes);
    // The transport's monotonic time, supplied before delivering messages.
    // The WORMHEAD greeting timeout runs independently of the WA map timer.
    void tick(Milliseconds now);
    // The slot's connection is gone; the next pass takes its player out.
    void connection_lost(std::size_t slot);
    // The 10 ms timer's pass: players whose connection is gone leave, and a
    // map file in pieces goes on to every slot whose connection holds nothing
    // more to send (`unsent`: the bytes each slot's connection still holds;
    // what take_outgoing has not taken counts too). Between rounds a player
    // whose connection is gone is back from the round at once and leaves once
    // every present row is back; the match-over screen sends no pieces.
    void pass(const std::array<std::size_t, HOST_SLOTS>& unsent);
    // The host's ready button: its ready flag turns over and every player is
    // told, once a team is in the lobby, and on the end screen once every
    // present row is back.
    void press_ready();
    [[nodiscard]] bool can_press_ready() const;

    // The host brings a team of its store: into the first free team slot, with
    // the colour of the host's first team or the first free one and the worms
    // a player's team gets; every ready flag cleared and every player sent the
    // team (TEAM_ADDED, owner 0). False when no team slot is free, a team of
    // its name is in, or it is a computer team (+154, not hosted). `place` is
    // its place in the store; the caller marks the store's team brought (+0 =
    // 2).
    bool bring_team(std::uint8_t place, const StoredTeam& team);
    // Any team in the lobby taken out: every ready flag cleared, TEAM_REMOVED
    // to every player. False for a free team slot.
    bool take_out_team(std::size_t team_slot);
    // A player sent away: every ready flag cleared, GAME_CLOSED to the player
    // and its slot closed; the next pass takes the player out. Nothing for the
    // host's row.
    void kick(std::size_t row);
    // A team's buttons: its colour (0-5), handicap (-1 to 1) and worms (1-8,
    // 48 in the lobby at most). `wrap`: the control's notification goes round
    // past the last value (its +4 word); without it a step past the end does
    // nothing. Every ready flag is cleared and every player told (opcodes 22,
    // 23, 24).
    void step_colour(std::size_t team_slot, std::int32_t step, bool wrap);
    void step_handicap(std::size_t team_slot, std::int32_t step, bool wrap);
    void step_worms(std::size_t team_slot, std::int32_t step);
    // One of the scheme's options (opcodes 17-21 and 29): the byte set, the
    // scheme marked changed, every player told, every ready flag cleared. Worm
    // select and the number of wins take the scheme's oldest version again:
    // `oldest_version`, the caller's for the changed body. False for another
    // opcode or a locked scheme.
    bool set_option(Opcode which, std::uint8_t value, std::optional<std::int32_t> oldest_version = std::nullopt);
    // The scheme chosen: a built-in as it loads goes as BUILTIN_SCHEME, any
    // other as SCHEME at each player's length; every ready flag cleared. False
    // for a locked scheme.
    bool set_scheme(const HostedScheme& scheme);
    // The map chosen: sent to every player as a player who joins gets it (a
    // file in pieces starts again), every ready flag cleared.
    void set_map(HostedMap map);
    // WORMHEAD's own: replaces the rules of an open WORMHEAD lobby, sends
    // WORMHEAD_RULES to every joined player, marks mid-handshake slots so
    // welcome() sends the latest rules once they enter the lobby, and clears
    // every ready flag. Equal rules return true without sending anything or
    // clearing ready flags. False outside the lobby stage, when the scheme is
    // locked, for a WA compatibility lobby, or for empty or oversized rules.
    bool set_wormhead_rules(std::vector<std::uint8_t> rules);
    // WORMHEAD's own: new rules and the scheme they came with, chosen
    // together. The rules go as set_wormhead_rules sends them, then the
    // scheme as set_scheme does. Where the rules are refused the scheme
    // stays too, and nothing is sent.
    bool set_scheme_with_rules(const HostedScheme& scheme, std::vector<std::uint8_t> rules);
    // A chat line of the host's, "TYPE:FROM:TO:TEXT" as the chat box writes
    // it: to every player and shown, in the lobby and between rounds, where
    // the chat box is; or to one row's player and not shown.
    void say(std::string_view line);
    void say_to(std::size_t row, std::string_view line);

    // WORMHEAD's own: the rows of the players whose game owes an answer to a
    // change of the game's rules and has given none for RULES_ANSWER_GRACE or
    // longer, in the lobby's order. The time runs from the change, and again
    // from each answer while more are owed: a game that answers is there, and
    // only behind the host's changes. The start waits for every answer, and a
    // player whose game gives none holds it until the host takes the player
    // out.
    [[nodiscard]] std::vector<std::size_t> rows_late_with_rules() const;

    // The start button as it stands.
    [[nodiscard]] StartPlan start_plan() const;
    // The start, when start_plan() can start: a player older than 121 is sent
    // the scheme again with its ready flag when the scheme holds a value those
    // builds lack, every player gets START (the seed, 'GSAW', the logic
    // version), and a slot that is not in the lobby is closed. The lobby then
    // takes nothing more.
    bool start(std::int32_t seed);

    [[nodiscard]] bool started() const { return stage_ == HostStage::PLAYING; }

    // The match's logic version as the start played it (0 before the first
    // start).
    [[nodiscard]] std::int32_t logic_version() const { return logic_version_; }

    // Once started: a lobby slot's stream as the start left it, for the
    // round's session (as Client::hand_over).
    [[nodiscard]] framing::Receiver hand_over(std::size_t slot);

    // After the round: a slot's stream back from the round's session
    // (wh::protocol::session::StreamLink::take_receiver), on the lobby's
    // channel again. A slot not given back reads a new stream.
    void take_back(std::size_t slot, framing::Receiver stream);
    // The round handed over has been played (the match's first round or a
    // later one). An unfinished round closes every connection. Otherwise the
    // win is counted on the lobby's teams as the client counts it, every row's
    // back flag is cleared but the host's, and the end screen or the
    // match-over screen opens with the players' call back running; the end
    // screen also clears every ready flag, after the first round too. What
    // arrived on the streams is read then.
    void round_played(const RoundOver& over);
    // Every 2 s while calling_back(): RETURN_CALL to every player while a
    // present row is not back; false once every row is (the timer stops, as a
    // RETURNED that brings the last row back stops it).
    bool return_call();

    [[nodiscard]] bool calling_back() const { return calling_back_; }

    // Every present row is back from the round (row +117).
    [[nodiscard]] bool everyone_back() const;
    // The end screen's start button takes a press (over the lobby's start
    // check): it shows, and every present row is back and ready, or the host
    // is alone, ready or not.
    [[nodiscard]] bool can_start_next_round() const;
    // The end screen shows its start button and the host's ready button while
    // as many allied groups have a team in as the round played needs: two, or
    // one after a round of one group (the alliances in the round). A player
    // leaving with the last team of the other side hides both; no team comes
    // in until the match is over, so nothing shows them again.
    [[nodiscard]] bool next_round_shows() const;
    // Its press, when it takes one: START to every player with `seed` (the
    // rolling seed the round left) and the match's logic version; the caller
    // then hands the streams over again, as after start.
    bool start_next_round(std::int32_t seed);
    // The back-to-lobby buttons: the end screen's once everyone is back and
    // every present player's build is logic version 67 or newer, the
    // match-over screen's once everyone is back.
    [[nodiscard]] bool can_go_back_to_lobby() const;
    // The present players' rows whose build is older than logic version 67,
    // which keep the end screen's back-to-lobby button off, in order.
    [[nodiscard]] std::vector<std::size_t> rows_too_old_to_go_back() const;
    // The rows whose connection is gone with no word from the player, and
    // those whose player said on the end screen that it leaves the game
    // (QUITTING) before its connection went. Between rounds such a row counts
    // as back at once, and goes once everyone is; WA.exe shows nothing of it
    // until then.
    [[nodiscard]] std::vector<std::size_t> lost_rows() const;
    [[nodiscard]] std::vector<std::size_t> left_rows() const;
    // BACK_TO_LOBBY to every player, and the host's lobby again: the players,
    // teams, scheme and map stay, every team's wins are cleared, players
    // before 134 get a generated map's name again, and players may join again.
    bool back_to_lobby();
    // The leave buttons between rounds: every connection closed, nothing sent.
    void end_game();

    [[nodiscard]] HostStage stage() const { return stage_; }

    // Framed bytes for a slot's connection, in order.
    [[nodiscard]] std::vector<std::uint8_t> take_outgoing(std::size_t slot);

    [[nodiscard]] SlotStep step(std::size_t slot) const { return slots_.at(slot).step; }

    // The row a slot's player has, -1 for none.
    [[nodiscard]] std::int32_t row_of(std::size_t slot) const { return slots_.at(slot).row; }

    // A slot's logic version from its join request.
    [[nodiscard]] std::int32_t version_of(std::size_t slot) const { return slots_.at(slot).version; }

    // Whether a slot still gets the map file in pieces.
    [[nodiscard]] bool map_pending(std::size_t slot) const { return slots_.at(slot).map_offset >= 0; }

    [[nodiscard]] const std::array<PlayerRow, PLAYER_ROWS>& rows() const { return rows_; }

    [[nodiscard]] std::size_t player_count() const { return players_; }

    [[nodiscard]] std::vector<LobbyTeam> teams() const;

    [[nodiscard]] std::size_t team_count() const { return team_total_; }

    [[nodiscard]] const HostedScheme& scheme() const { return options_.scheme; }

    [[nodiscard]] const HostedMap& map() const { return options_.map; }

    // The game's WORMHEAD rules, none for a game WA.exe plays.
    [[nodiscard]] const std::vector<std::uint8_t>& wormhead_rules() const { return options_.wormhead_rules; }

    // The players turned away since the last call, the first first (the
    // last 100, as the chat keeps). WA.exe keeps no such list: its host
    // screen shows nothing of them.
    [[nodiscard]] std::vector<RefusedPlayer> take_refused();

    // The chat lines the host's screen shows, oldest first (the last 100):
    // the players' lines to everyone and their private lines to the host.
    [[nodiscard]] const std::deque<ChatLine>& chat() const { return chat_; }

private:
    struct Slot {
        SlotStep step = SlotStep::FREE;
        framing::Receiver receiver{framing::Channel::LOBBY};
        std::vector<std::uint8_t> outgoing;
        std::uint32_t address = 0;
        std::int32_t version = 0;
        std::int32_t row = -1;
        std::string nick;
        // The map file's next piece, -1 when it is all sent; the
        // player's ready flag is taken only then.
        std::int64_t map_offset = -1;
        // The connection is gone, and its player has not left yet.
        bool lost = false;
        Milliseconds greeted_at = 0;
        // The player said it leaves the game (QUITTING on the end screen),
        // which WA.exe only answers.
        bool quitting = false;
        // WORMHEAD's own: rules changed after this slot's greeting was sent,
        // so welcome() delivers WORMHEAD_RULES once the slot enters the lobby.
        bool rules_changed = false;
        // WORMHEAD's own: mid-lobby rule updates sent to this slot that have
        // not yet been acknowledged with WORMHEAD_RULES_ANSWER.
        std::size_t pending_rules_acks = 0;
        // Since when the slot has given none of them: when the oldest went
        // out, or when its last answer came while more were owed.
        Milliseconds rules_silent_since = 0;
    };

    [[nodiscard]] bool in_lobby(std::size_t slot) const;
    // The allied groups 0 to 5, as WA.exe's callers count: the allied groups,
    // the colours, that have a team in.
    [[nodiscard]] std::size_t alliances() const;
    void send(std::size_t slot, std::span<const std::uint8_t> message);
    // Every slot in the lobby; all but one.
    void send_all(std::span<const std::uint8_t> message);
    void send_others(std::span<const std::uint8_t> message, std::size_t except);
    void close(std::size_t slot);
    void drain(std::size_t slot);

    void join_message(std::size_t slot, std::span<const std::uint8_t> message);
    void take_join(std::size_t slot, std::span<const std::uint8_t> message);
    void take_password(std::size_t slot, std::span<const std::uint8_t> message);
    void take_player_info(std::size_t slot, std::span<const std::uint8_t> message);
    // GAME_FULL's two checks: the lobby is full.
    [[nodiscard]] bool full() const;
    void refuse(std::size_t slot, Opcode answer);
    // refuse(), and the player kept for take_refused().
    void turn_away(std::size_t slot, Opcode answer, Refusal refusal, std::string_view nick);
    void remember_refused(std::size_t slot, Refusal refusal, std::string_view nick);
    void accept_join(std::size_t slot);
    // The password asked for, or the player accepted (the join's end).
    void admit(std::size_t slot);
    void take_wormhead_answer(std::size_t slot, std::span<const std::uint8_t> message);
    void welcome(std::size_t slot, const JoiningPlayer& player, std::size_t row);

    void lobby_message(std::size_t slot, std::span<const std::uint8_t> message);
    void end_screen_message(std::size_t slot, std::span<const std::uint8_t> message);
    void match_over_message(std::size_t slot, std::span<const std::uint8_t> message);
    void take_returned(std::span<const std::uint8_t> message);
    void send_returned_rows();
    void round_pass(const std::array<std::size_t, HOST_SLOTS>& unsent);
    // The rows whose connection is gone, after the player's QUITTING or
    // with no word.
    [[nodiscard]] std::vector<std::size_t> gone_rows(bool quitting) const;
    void reopen_lobby();
    void close_all();
    [[nodiscard]] bool chat_open() const;
    void take_chat(std::size_t slot, std::span<const std::uint8_t> message);
    void take_ready(std::size_t slot, std::span<const std::uint8_t> message);
    void take_team_removed(std::size_t slot, std::span<const std::uint8_t> message);
    void take_team_added(std::size_t slot, std::span<const std::uint8_t> message);
    void take_wormhead_rules_answer(std::size_t slot, std::span<const std::uint8_t> message);

    void take_scheme(const HostedScheme& scheme);
    void send_scheme(std::size_t slot);
    void send_map(std::size_t slot);
    [[nodiscard]] std::int8_t colour_for(std::uint8_t owner) const;
    [[nodiscard]] std::uint8_t new_team_worms() const;
    // One more rules update goes to the slot, which owes an answer for it.
    void await_rules_answer(Slot& slot);
    [[nodiscard]] bool has_pending_rules_acks() const;
    [[nodiscard]] Readiness readiness() const;
    [[nodiscard]] bool team_in(std::size_t team_slot) const;
    [[nodiscard]] bool row_in(std::size_t row) const;
    void send_map_piece(std::size_t slot);
    void leave(std::size_t slot);
    void drop_row(std::size_t row);
    void unready_host();
    void clear_ready();
    void clear_back();
    void remove_team(std::size_t index);
    void remember(const ChatLine& line);

    HostOptions options_;
    const SchemeSource* schemes_;
    std::array<Slot, HOST_SLOTS> slots_{};
    std::array<PlayerRow, PLAYER_ROWS> rows_{};
    std::array<TeamData, TEAM_SLOTS> teams_{};
    std::size_t players_ = 1;
    std::size_t team_total_ = 0;
    std::deque<ChatLine> chat_;
    std::deque<RefusedPlayer> refused_;
    // The file the pieces come from: the map file as the last player whose
    // pieces started found it.
    std::vector<std::uint8_t> pieces_;
    HostStage stage_ = HostStage::LOBBY;
    Milliseconds now_ = 0;
    // The match's logic version, as the start played it.
    std::int32_t logic_version_ = 0;
    // The allied groups the last round started with (the match setup counts
    // them as the round is built).
    std::size_t round_alliances_ = 0;
    // The call back runs.
    bool calling_back_ = false;
};

}  // namespace wh::protocol::lobby
