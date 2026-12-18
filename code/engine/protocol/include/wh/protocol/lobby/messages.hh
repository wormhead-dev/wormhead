// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby -- the messages of a WA.exe 3.8.1 network lobby, the
// game's own TCP protocol between a host and the players who join it (a
// WormNET game is the same, with the game's WormNET id in the join request).
//
// A message is the body of a channel-1 frame (framing.hh): a u16 opcode, a u16
// 0 and the opcode's fields, little endian. The client's messages are built
// here as the join dialog and the client lobby build them; the host's messages
// are read as the client reads them (the client lobby), with the host's
// builders for tests and a future host. A reader checks what WA.exe checks
// before it uses a field; where WA.exe would read past a short message (into
// whatever its receive buffer held), the reader refuses the message instead.
#pragma once

#include <wh/protocol/lobby/version_info.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::protocol::lobby {

enum class Opcode : std::uint16_t {
    CHAT = 0,
    JOIN = 4,
    PLAYER_INFO = 5,
    PASSWORD = 6,
    PASSWORD_REQUIRED = 7,
    ACCEPTED = 8,
    WRONG_PASSWORD = 9,
    NICK_REFUSED = 10,
    PLAYER_LIST = 11,
    TEAM = 12,
    SCHEME = 13,
    PLAYER_JOINED = 14,
    READY = 15,
    TEAM_REMOVED = 16,
    ROUND_TIME = 17,
    TURN_TIME = 18,
    NUMBER_OF_WINS = 19,
    WORM_SELECT = 20,
    WORM_ENERGY = 21,
    TEAM_COLOUR = 22,
    TEAM_HANDICAP = 23,
    TEAM_WORMS = 24,
    PLAYER_LEFT = 25,
    TEAM_ADDED = 26,
    GAME_CLOSED = 27,
    START = 28,
    WORM_PLACEMENT = 29,
    BACK_TO_LOBBY = 30,  // after the match: the host's lobby again (docs/design/lobby/after-the-round.md)
    BUILTIN_SCHEME = 31,
    MAP = 32,
    MAP_FILE = 33,
    CHALLENGE = 34,
    CHALLENGE_ANSWER = 35,
    RETURN_CALL = 36,    // after a round, the host asks who is back from it
    RETURNED = 37,       // a player is back
    RETURNED_ROWS = 38,  // the rows that are back
    GAME_FULL = 39,
    QUITTING = 40,    // a player leaves between rounds
    QUIT_TAKEN = 41,  // the host's answer
    TEAM_REFUSED = 42,  // the host took no team: full, or its name in use (2 bytes)
    MAP_CHUNK = 43,
    WRONG_GAME_ID = 46,
    MATCH_WINNER = 45,  // the match-over screen's report of the last round's winner
    WRONG_PROTOCOL = 47,
    PING = 48,
    ROUND_WINNER = 49,  // the end screen's report of the round's winner
    TEAM_COLOUR_GROUP = 50,
    // WORMHEAD's own, which no WA.exe sends or reads (docs/roadmap/
    // battle-royale.md): a game with WORMHEAD rules greets a joining player
    // with them, and wormhead answers.
    WORMHEAD_GREETING = 0x5748,
    WORMHEAD_ANSWER = 0x5749,
    // In a game with WORMHEAD rules the host gives each player its seat as a
    // round starts, a player names its seat on a new connection after its own
    // was lost, and the host sends the round's point in pieces.
    WORMHEAD_SEAT = 0x574A,
    WORMHEAD_REJOIN = 0x574B,
    WORMHEAD_POINT = 0x574C,
};

// The most a client reads of one message, header included (the receive buffer
// of the join dialog and of the client lobby).
inline constexpr std::size_t MAX_MESSAGE_SIZE = 65000;

inline constexpr std::size_t NICK_SIZE = 17;
inline constexpr std::size_t GAME_ID_SIZE = 41;
inline constexpr std::size_t LEAGUE_SIZE = 40;
inline constexpr std::size_t PASSWORD_SIZE = 16;
inline constexpr std::size_t PLAYER_ROW_SIZE = 120;
inline constexpr std::size_t PLAYER_ROWS = 13;
inline constexpr std::size_t TEAM_DATA_SIZE = 3451;
inline constexpr std::size_t TEAM_SLOTS = 6;
inline constexpr std::size_t SCHEME_BODY_SIZE = 402;
inline constexpr std::size_t SCHEME_EXTENDED_OFFSET = 0x124;
inline constexpr std::size_t SCHEME_EXTENDED_SIZE = 110;

// The opcode of a message: nothing under 2 bytes (WA.exe drops those).
[[nodiscard]] std::optional<Opcode> opcode_of(std::span<const std::uint8_t> message);

// Why a host's message is refused.
enum class MessageError : std::uint8_t {
    TOO_SHORT,     // shorter than the fields WA.exe reads
    OUT_OF_RANGE,  // a number WA.exe range-checks
    BAD_TEXT,      // a text with no terminator where WA.exe looks for one
};

template <typename T>
using Parsed = std::expected<T, MessageError>;

// ---- What the client sends ---------------------------------------------

// The game's rand() (state * 214013 + 2531011): the join request's numbers
// come from it. Seeded by the caller.
class RandGenerator {
public:
    explicit RandGenerator(std::uint32_t seed) : state_(seed) {}

    std::uint32_t next();

private:
    std::uint32_t state_;
};

inline constexpr std::size_t JOIN_BLOCK_WORDS = 16;
using JoinBlock = std::array<std::uint32_t, JOIN_BLOCK_WORDS>;

// The join request's 16 numbers: 16000500, 16000500, 17000500 (the host reads
// the first as 16000000 + the client's logic version), then 13 numbers WA.exe
// draws from rand(). The CD check WA.exe then runs over them only keeps sums
// for a challenge a 3.8.1 host never sends a 500 client (opcode 34).
[[nodiscard]] JoinBlock join_block(RandGenerator& random);

// Opcode 4, 124 bytes: the nick (16 bytes copied, then 0), the WormNET game id
// as text (39 bytes copied, then 0, 0), the block.
[[nodiscard]] std::vector<std::uint8_t> join_request(std::string_view nick, std::string_view game_id,
                                                     const JoinBlock& block);

// Opcode 5, 110 bytes (the answer to opcode 8): the nick, the version blob,
// the flag, a league player's text (39 bytes copied, then 0) and the league
// byte; both are 0 outside a league.
struct PlayerInfo {
    std::string nick;
    VersionBlob blob{};
    std::uint8_t flag = 1;
    std::string league;
    std::uint8_t league_byte = 0;
};

[[nodiscard]] std::vector<std::uint8_t> player_info(const PlayerInfo& info);

// Opcode 6, 20 bytes (the answer to opcode 7): the password, 16 bytes copied,
// then 0. The game leaves the 20th byte unset; 0 here.
[[nodiscard]] std::vector<std::uint8_t> password_answer(std::string_view password);

// Opcode 15, 12 bytes: the ready flag and the player's row (the client's ready
// button; the host echoes it to everyone).
struct ReadyFlag {
    std::int32_t ready = 0;
    std::int32_t row = 0;

    friend bool operator==(const ReadyFlag&, const ReadyFlag&) = default;
};

[[nodiscard]] std::vector<std::uint8_t> ready_flag(const ReadyFlag& flag);
// Opcode 15 as the client lobby reads it: 12 bytes or more.
[[nodiscard]] Parsed<ReadyFlag> read_ready_flag(std::span<const std::uint8_t> message);

// ---- What the host reads ----------------------------------------

// Opcode 4 as the host reads it: 84 bytes is an older build's request, which
// carries no version words; otherwise 124 bytes or more. The nick is the
// text at +2 when a zero ends it within 17 bytes (the host refuses the nick
// otherwise); the game id is the 40 bytes at +19, which the host compares as
// strncmp does; the versions are the block's first three words.
inline constexpr std::size_t OLD_JOIN_SIZE = 84;
inline constexpr std::size_t JOIN_GAME_ID_COMPARED = 40;

struct JoinRequest {
    std::optional<std::string> nick;
    std::array<std::uint8_t, JOIN_GAME_ID_COMPARED> game_id{};
    std::optional<std::array<std::uint32_t, 3>> versions;
};

[[nodiscard]] Parsed<JoinRequest> read_join_request(std::span<const std::uint8_t> message);
// strncmp(the join's game id, `id`, 40) == 0, the host's check.
[[nodiscard]] bool same_game_id(const JoinRequest& join, std::string_view id);

// Opcode 5 as the host reads it: 110 bytes or more. The host zeroes +67, the
// blob's last byte, before it reads anything (the blob is then rewritten,
// host_version_blob); the nick (+2) and the league text (+69) are taken when
// a zero ends them within 17 and 41 bytes; the flag is a signed byte.
struct JoiningPlayer {
    std::optional<std::string> nick;
    VersionBlob blob{};
    std::int8_t flag = 0;
    std::optional<std::string> league;
    std::uint8_t league_byte = 0;
};

[[nodiscard]] Parsed<JoiningPlayer> read_joining_player(std::span<const std::uint8_t> message);

// Opcode 6 as the host reads it: 20 bytes or more, the password at +2 when a
// zero ends it within 17 bytes (the host refuses it otherwise).
[[nodiscard]] Parsed<std::optional<std::string>> read_password_answer(std::span<const std::uint8_t> message);

// ---- What the host sends ---------------------------------------------------

// Opcode 8: the host's logic version, when the message carries one (8 bytes or
// more). The join dialog refuses a version under 59.
[[nodiscard]] Parsed<std::optional<std::int32_t>> read_accepted(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> accepted(std::int32_t version);

// A row of the host's player table, as the player list and the player-joined
// message fill it.
using PlayerRow = std::array<std::uint8_t, PLAYER_ROW_SIZE>;

namespace row {
inline constexpr std::size_t NICK = 0;
inline constexpr std::size_t BLOB = 17;
inline constexpr std::size_t LEAGUE = 66;
inline constexpr std::size_t MACHINE = 108;  // i16: the host's connection, -1 for the host
inline constexpr std::size_t TEAM_COUNT = 110;
inline constexpr std::size_t FLAG = 112;  // i32, 1-50
inline constexpr std::size_t PRESENT = 116;
inline constexpr std::size_t LOADED = 117;
inline constexpr std::size_t READY = 118;
inline constexpr std::size_t LEAGUE_BYTE = 119;
}  // namespace row

// The C string at `offset` of a row (it may run on into the next fields, as
// WA.exe's checks allow); empty when no terminator follows in the row.
[[nodiscard]] std::string row_text(const PlayerRow& player, std::size_t offset);

// A present row as the join dialog and the client lobby accept it: present 1,
// loaded and ready 0 or 1, flag 1-50, nick under 17 bytes, blob under 49,
// league text under 41, and from logic version 121 (`version`, the host's) a
// nick of the allowed characters. A row that is not present passes when its
// present byte is 0.
[[nodiscard]] bool row_valid(const PlayerRow& player, std::int32_t version);

// Opcode 11, 1572 bytes or more: the client's row (1-12), the 13 rows (each
// row_valid) and the counts (players 1-13, teams up to 6); `version` is the
// host's logic version.
struct PlayerList {
    std::int32_t own_row = 0;
    std::array<PlayerRow, PLAYER_ROWS> rows{};
    std::uint8_t players = 0;
    std::uint8_t unknown_1 = 0;
    std::uint8_t teams = 0;
};

[[nodiscard]] Parsed<PlayerList> read_player_list(std::span<const std::uint8_t> message, std::int32_t version);
[[nodiscard]] std::vector<std::uint8_t> player_list(const PlayerList& list);

// The characters a nick may use from logic version 121 (checked by the
// client): from 33 up, except ':', 0x7F, 0x95, 0xA0, 0xA4 and 0xB5-0xBE. An
// empty nick is refused.
[[nodiscard]] bool nick_allowed(std::string_view nick);

// A team as the lobby keeps it (TeamData, 3451 bytes).
using TeamData = std::array<std::uint8_t, TEAM_DATA_SIZE>;

namespace team {
inline constexpr std::size_t OWNER = 0;   // i8: the owner's row; from version 476 -100 to -1 are the host's
inline constexpr std::size_t COLOUR = 1;  // 0-5
inline constexpr std::size_t WINS = 2;    // the match's rounds won
inline constexpr std::size_t NAME = 3;    // 17 bytes
inline constexpr std::size_t SPEECH = 0x14;
inline constexpr std::size_t FANFARE = 0x55;  // the fanfare's path, 65 bytes as the add message carries them
inline constexpr std::size_t WORMS = 0x98;     // 1-8
inline constexpr std::size_t HANDICAP = 0x99;  // i8, -1 to 1
inline constexpr std::size_t PASSIVE = 0x9A;
inline constexpr std::size_t WORM_NAMES = 0x9B;  // 8 x 17 bytes
inline constexpr std::size_t ACTIVE = 0x124;
}  // namespace team

// The C string at `offset` of a team (team::name, team::speech,
// team::fanfare); empty when no terminator follows in the team.
[[nodiscard]] std::string team_text(const TeamData& data, std::size_t offset);

// Opcode 12, 3460 bytes or more: a team's slot and its TeamData.
struct TeamMessage {
    std::int32_t slot = 0;
    TeamData team{};
};

[[nodiscard]] Parsed<TeamMessage> read_team(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> team_message(const TeamMessage& message);

// Opcode 13: the scheme, 228 bytes or more: the built-in it starts from
// (-1 for none), the modified flag and the scheme's bytes from +9.
struct SchemeMessage {
    std::int32_t builtin = -1;
    std::uint8_t modified = 0;
    std::vector<std::uint8_t> bytes;
    // The message's whole length, which decides how much WA.exe copies.
    std::size_t length = 0;
};

[[nodiscard]] Parsed<SchemeMessage> read_scheme(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> scheme_message(std::int32_t builtin, std::uint8_t modified,
                                                       std::span<const std::uint8_t> bytes);

// Opcode 31: a built-in scheme, 8 bytes or more, its index 1-17.
[[nodiscard]] Parsed<std::int32_t> read_builtin_scheme(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> builtin_scheme(std::int32_t index);

// Opcode 14: a player who joined (the host sends 112 bytes; the client reads
// up to +110 without a length check, so shorter is refused here). The blob is
// cut at +67 as the client cuts it.
struct PlayerJoined {
    std::string nick;
    VersionBlob blob{};
    std::int8_t flag = 0;
    std::int8_t machine = 0;
    std::string league;
    std::uint8_t league_byte = 0;
};

[[nodiscard]] Parsed<PlayerJoined> read_player_joined(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> player_joined(const PlayerJoined& player);

// Opcode 16: a team taken out, by name (+4, under 17 bytes and within the
// message).
[[nodiscard]] Parsed<std::string> read_team_removed(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> team_removed(std::string_view name);

// Opcodes 17-21 and 29: one scheme option byte at +4 (the client reads it
// without a length check; shorter than 5 bytes is refused here).
[[nodiscard]] Parsed<std::uint8_t> read_option(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> option(Opcode which, std::uint8_t value);
// The same as the host sends it: 8 bytes, the byte widened to a word at +4,
// zero-extended for worm energy (21) and sign-extended for the others.
[[nodiscard]] std::vector<std::uint8_t> host_option(Opcode which, std::uint8_t value);
// The option byte each of those opcodes sets, by its offset in the scheme (as
// the client picks it): round time, turn time, wins, worm select, worm energy,
// worm placement.
[[nodiscard]] std::optional<std::size_t> option_offset(Opcode which);

// Opcodes 22, 23, 24 and 50: a team's slot (under 6) and a step.
struct TeamStep {
    std::uint32_t slot = 0;
    std::int32_t step = 0;
};

[[nodiscard]] Parsed<TeamStep> read_team_step(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> team_step(Opcode which, const TeamStep& step);

// Opcode 25: the row of a player who left, 1-12.
[[nodiscard]] Parsed<std::int32_t> read_player_left(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> player_left(std::int32_t row);

// Opcode 26, 3456 bytes or more (1664 is an older build's, refused from
// version 59): a team added, in its compact form. The fields the client takes
// are named; turning them into a TeamData is the client's.
inline constexpr std::size_t TEAM_ADDED_SIZE = 3456;

struct TeamAdded {
    std::int32_t owner = 0;
    std::string name;
    std::vector<std::uint8_t> bytes;  // the whole message
};

[[nodiscard]] Parsed<TeamAdded> read_team_added(std::span<const std::uint8_t> message);
// The compact form of `data` owned by `owner`, as the client lobby reads it back.
[[nodiscard]] std::vector<std::uint8_t> team_added(std::int32_t owner, const TeamData& data);
// The TeamData the client lobby builds from a compact team, given the colour
// and worm count it picks.
[[nodiscard]] TeamData team_from_added(std::span<const std::uint8_t> message, std::int8_t colour, std::uint8_t worms);

// A team of the player's own store, as the game reads it from WG.WGT: what
// the client's add message is made from. Paths have their 33rd byte zero.
inline constexpr std::size_t STORED_TEAM_SIZE = 3856;
using StoredTeam = std::array<std::uint8_t, STORED_TEAM_SIZE>;

namespace stored {
inline constexpr std::size_t IN_USE = 0;  // 1 loaded, 2 brought into a lobby
inline constexpr std::size_t NAME = 1;    // 17 bytes
inline constexpr std::size_t WORM_NAMES = 18;  // 8 x 17 bytes
inline constexpr std::size_t CPU_LEVEL = 154;
inline constexpr std::size_t SPEECH = 155;  // 33 bytes
inline constexpr std::size_t SPEECH_BUILT_IN = 188;
inline constexpr std::size_t FANFARE = 189;  // 33 bytes
inline constexpr std::size_t FANFARE_BUILT_IN = 222;
inline constexpr std::size_t GRAVE = 223;
inline constexpr std::size_t GRAVE_FILE = 224;     // 33 bytes, when the grave is custom
inline constexpr std::size_t GRAVE_PALETTE = 257;  // 256 x 4 bytes
inline constexpr std::size_t GRAVE_PIXELS = 1281;  // 24 x 32
inline constexpr std::size_t TEAM_WEAPON = 2049;
inline constexpr std::size_t STATISTICS = 2052;  // 5 x 12 bytes, 8 of each from the file
inline constexpr std::size_t MISSIONS = 2112;    // 33 x 8 bytes
inline constexpr std::size_t FLAG_FILE = 2376;   // 33 bytes
inline constexpr std::size_t FLAG_BUILT_IN = 2409;
inline constexpr std::size_t FLAG_PALETTE = 2410;  // 256 x 4 bytes
inline constexpr std::size_t FLAG_PIXELS = 3434;   // 20 x 17
inline constexpr std::size_t DEATHMATCH_RANK = 3774;
inline constexpr std::size_t TRAINING_SCORES = 3776;  // 16 dwords
inline constexpr std::size_t TRAINING_MEDALS = 3840;  // 16 bytes
}  // namespace stored

// Opcode 26 as the client sends it to bring a team of its store into the
// lobby: 3456 bytes, the team's fields copied from its stored record as the
// client copies them (the speech and fanfare fields take 65 bytes from the
// record, past the path's end), its place in the store at +294. The host adds
// the team and echoes the message to every player, or answers TEAM_REFUSED.
[[nodiscard]] std::vector<std::uint8_t> bring_team(std::int32_t owner, std::uint8_t place, const StoredTeam& team);
// Opcode 16 as the client sends it to take one of its teams back: 22 bytes,
// the team's name at +4. The host removes it and echoes the message to every
// player.
[[nodiscard]] std::vector<std::uint8_t> take_back_team(std::string_view name);

// Opcode 28: the host starts: the seed, then 'GSAW' and the logic version. 12
// bytes without the magic only from an older build; 16 bytes or more with
// 'GSAW' carry the version, which must be -4 to 500.
inline constexpr std::uint32_t START_MAGIC = 0x57415347;  // "GSAW"

struct StartGame {
    std::int32_t seed = 0;
    std::optional<std::int32_t> logic_version;

    friend bool operator==(const StartGame&, const StartGame&) = default;
};

// `version` is the client's: a 12-byte start is taken only under 2.
[[nodiscard]] Parsed<StartGame> read_start(std::span<const std::uint8_t> message, std::int32_t version);
[[nodiscard]] std::vector<std::uint8_t> start_game(const StartGame& start);

// The most bytes a map descriptor's text has, the zero after it not
// counted.
inline constexpr std::size_t MAP_TEXT_LENGTH = 32;
// A map descriptor's bytes: its text, zeros after it, and the flag.
using MapBytes = std::array<std::uint8_t, MAP_TEXT_LENGTH + 2>;

// Opcode 32: a generated map's descriptor, 36 bytes or more, its text at +2
// under 33 bytes; +35 is a flag.
struct MapDescriptor {
    MapBytes bytes{};  // +2 to +35
    std::string text;
};

[[nodiscard]] Parsed<MapDescriptor> read_map(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> map_descriptor(const MapBytes& bytes);

// A map of the map library as its descriptor names it: `name`, cut to
// MAP_TEXT_LENGTH bytes, and the flag set when the map is a cavern.
[[nodiscard]] MapBytes named_map(std::string_view name, bool cavern);
// The text `bytes` hold, a named map's name, as the wire's bytes: up to its
// zero, MAP_TEXT_LENGTH bytes at most.
[[nodiscard]] std::string map_text(const MapBytes& bytes);

// Opcode 33: a whole map file, its length at +4.
[[nodiscard]] Parsed<std::vector<std::uint8_t>> read_map_file(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> map_file(std::span<const std::uint8_t> data);

// Opcode 43: a piece of a map file: the file's length, the piece's offset, its
// length and bytes. WA.exe checks that the piece's length plus 8 fits the
// message (it copies from +16; here the bytes must be there) and that the
// offset, unsigned, is not past the file's length less the piece's; here a
// piece longer than the file is refused too.
struct MapChunk {
    std::int32_t total = 0;
    std::int32_t offset = 0;
    std::vector<std::uint8_t> data;
};

[[nodiscard]] Parsed<MapChunk> read_map_chunk(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> map_chunk(std::int32_t total, std::int32_t offset,
                                                  std::span<const std::uint8_t> data);

// Opcode 0: a chat line, 3 bytes or more, its text from +2 (no zero word after
// this opcode); the last byte is taken as a terminator. The text is
// "TYPE:FROM:TO:TEXT" (split at the first three ':').
struct ChatLine {
    std::string type;
    std::string from;
    std::string to;
    std::string text;
    bool split = false;  // false when the line has fewer than three ':'; `text` is then the whole line
};

[[nodiscard]] Parsed<ChatLine> read_chat(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> chat(std::string_view line);

// ---- After a round (docs/design/lobby/after-the-round.md) ------------------------

// An opcode and a word, 8 bytes (the word at +4): RETURN_CALL (a zero word,
// the host's call back), RETURNED and QUITTING (the client's row), QUIT_TAKEN
// (a zero word), ROUND_WINNER and MATCH_WINNER (the round's winner's alliance
// or -1).
[[nodiscard]] std::vector<std::uint8_t> word_message(Opcode opcode, std::int32_t word);
// The word of such a message, 8 bytes or more (the host reads RETURNED's row
// so).
[[nodiscard]] Parsed<std::int32_t> read_word_message(std::span<const std::uint8_t> message);

// Opcode 38: every row's back flag, 16 bytes or more, the 13 flags from +2
// (the host's match-over screen sends them; the end screen and the match-over
// screen read them).
using ReturnedRows = std::array<std::uint8_t, PLAYER_ROWS>;
[[nodiscard]] Parsed<ReturnedRows> read_returned_rows(std::span<const std::uint8_t> message);
[[nodiscard]] std::vector<std::uint8_t> returned_rows(const ReturnedRows& rows);

// Messages that are an opcode alone: 2 bytes.
[[nodiscard]] std::vector<std::uint8_t> bare(Opcode opcode);

// ---- WORMHEAD's own ------------------------------------------------------

// WORMHEAD_GREETING: {opcode, 0, the rules}, the game's WORMHEAD rules as
// wh-assets' rules block writes them; the lobby only carries them. A greeting
// holds at least one byte of rules. The answer is WORMHEAD_ANSWER alone (bare).
[[nodiscard]] std::vector<std::uint8_t> wormhead_greeting(std::span<const std::uint8_t> rules);
[[nodiscard]] Parsed<std::vector<std::uint8_t>> read_wormhead_greeting(std::span<const std::uint8_t> message);

// WORMHEAD_SEAT is a word message (word_message), the seat's token.
// WORMHEAD_REJOIN: {opcode, 0, the row, the token}, 12 bytes.
struct Seat {
    std::int32_t row = 0;
    std::uint32_t token = 0;

    friend bool operator==(const Seat&, const Seat&) = default;
};

// The seats of a round: each row's token, none for a row not in the round.
using Seats = std::array<std::optional<std::uint32_t>, PLAYER_ROWS>;

[[nodiscard]] std::vector<std::uint8_t> wormhead_rejoin(const Seat& seat);
[[nodiscard]] Parsed<Seat> read_wormhead_rejoin(std::span<const std::uint8_t> message);

// The most bytes of the round's point (wh-match-engine's rejoin point), and
// of a piece of it.
inline constexpr std::size_t MOST_POINT_BYTES = std::size_t{1} << 26U;
inline constexpr std::size_t POINT_PIECE_SIZE = 60000;

// WORMHEAD_POINT: {opcode, 0, the point's whole size, where the piece goes,
// the piece}. A piece reaches no further than the whole, which is no more
// than MOST_POINT_BYTES.
struct PointPiece {
    std::uint32_t total = 0;
    std::uint32_t offset = 0;
    std::vector<std::uint8_t> bytes;

    friend bool operator==(const PointPiece&, const PointPiece&) = default;
};

[[nodiscard]] std::vector<std::uint8_t> wormhead_point(const PointPiece& piece);
[[nodiscard]] Parsed<PointPiece> read_wormhead_point(std::span<const std::uint8_t> message);

}  // namespace wh::protocol::lobby
