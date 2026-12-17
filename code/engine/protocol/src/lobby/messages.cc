// SPDX-License-Identifier: GPL-3.0-or-later
// The lobby's messages: the join dialog's, the client lobby's and the host's,
// each read as the other side reads it.
#include <wh/protocol/lobby/messages.hh>

#include <wh/protocol/bytes.hh>

#include <algorithm>
#include <iterator>

namespace wh::protocol::lobby {

namespace {

constexpr std::size_t HEADER_SIZE = 4;
constexpr std::size_t OPCODE_SIZE = 2;

constexpr std::uint32_t RAND_MULTIPLIER = 214013;
constexpr std::uint32_t RAND_INCREMENT = 2531011;
constexpr unsigned RAND_SHIFT = 16;
constexpr std::uint32_t RAND_MASK = 0x7FFF;

// The join block's fixed words and its random words' ranges.
constexpr std::uint32_t JOIN_VERSION_WORD = 16000000 + LOGIC_VERSION;
constexpr std::uint32_t JOIN_THIRD_WORD = 17000000 + LOGIC_VERSION;
constexpr std::array<std::uint32_t, 12> JOIN_MODULI{
    0xF42400, 0xC65D40,  0xD59F80,  0xD59F80, 0xD59F80, 0xE4E1C0,
    0xD59F80, 0x1036640, 0x30A32C0, 0x5B8D80, 0x5B8D80, 0x2160EC0,
};
constexpr std::uint32_t JOIN_FLOOR = 2000000;
constexpr std::uint32_t JOIN_LAST_MODULUS = 0x2625A00;
constexpr std::uint32_t JOIN_LAST_FLOOR = 10000000;

constexpr std::size_t JOIN_SIZE = 124;
constexpr std::size_t JOIN_NICK = 2;
constexpr std::size_t JOIN_GAME_ID = 19;
constexpr std::size_t GAME_ID_COPIED = 39;
constexpr std::size_t JOIN_BLOCK_AT = 60;
constexpr std::size_t JOIN_VERSIONS = 3;

constexpr std::size_t PLAYER_INFO_SIZE = 110;
constexpr std::size_t INFO_NICK = 2;
constexpr std::size_t INFO_BLOB = 19;
constexpr std::size_t INFO_FLAG = 68;
constexpr std::size_t INFO_LEAGUE = 69;
constexpr std::size_t LEAGUE_COPIED = 39;
constexpr std::size_t INFO_LEAGUE_BYTE = 109;
// The host's limits on what it reads of the player info: the nick within 17
// bytes, the league text within 41.
constexpr std::size_t INFO_LEAGUE_LENGTH = 40;

constexpr std::size_t NICK_COPIED = 16;
constexpr std::size_t PASSWORD_MESSAGE_SIZE = 20;

constexpr std::size_t READY_SIZE = 12;
// WORMHEAD_REJOIN's size, and WORMHEAD_POINT's before its piece.
constexpr std::size_t REJOIN_SIZE = 12;
constexpr std::size_t POINT_HEADER_SIZE = 12;
constexpr std::size_t ACCEPTED_SIZE = 8;
constexpr std::int32_t OLDEST_HOST_VERSION = 59;

constexpr std::size_t PLAYER_LIST_SIZE = 1572;
constexpr std::size_t LIST_ROWS = 8;
constexpr std::size_t LIST_PLAYERS = 1568;
constexpr std::size_t LIST_UNKNOWN = 1569;
constexpr std::size_t LIST_TEAMS = 1570;
constexpr std::int32_t FIRST_PLAYER_ROW = 1;
constexpr std::int32_t LAST_PLAYER_ROW = 12;

constexpr std::int32_t LOWEST_FLAG = 1;
constexpr std::int32_t HIGHEST_FLAG = 50;
constexpr std::size_t ROW_NICK_LENGTH = 16;
constexpr std::size_t ROW_BLOB_LENGTH = 48;
constexpr std::size_t ROW_LEAGUE_LENGTH = 40;
constexpr std::int32_t NICK_CHECK_VERSION = 121;

constexpr std::size_t TEAM_MESSAGE_SIZE = 3460;
constexpr std::size_t TEAM_AT = 8;

constexpr std::size_t SCHEME_MESSAGE_SIZE = 228;
constexpr std::size_t SCHEME_BYTES_AT = 9;
constexpr std::size_t BUILTIN_MESSAGE_SIZE = 8;
constexpr std::int32_t FIRST_BUILTIN = 1;
constexpr std::int32_t LAST_BUILTIN = 17;

constexpr std::size_t PLAYER_JOINED_SIZE = 112;
constexpr std::size_t PLAYER_JOINED_READ = 111;
constexpr std::size_t JOINED_NICK = 2;
constexpr std::size_t JOINED_BLOB = 19;
constexpr std::size_t JOINED_FLAG = 68;
constexpr std::size_t JOINED_MACHINE = 69;
constexpr std::size_t JOINED_LEAGUE = 70;
constexpr std::size_t JOINED_LEAGUE_BYTE = 110;

constexpr std::size_t TEAM_NAME_LENGTH = 16;
constexpr std::size_t OPTION_SIZE = 5;
constexpr std::size_t TEAM_STEP_SIZE = 12;
constexpr std::size_t PLAYER_LEFT_SIZE = 8;

// Where the client lobby takes a compact team's fields from, and where they
// go.
struct Moved {
    std::size_t from;
    std::size_t to;
    std::size_t size;
};

constexpr std::size_t ADDED_OWNER = 4;
constexpr std::size_t ADDED_NAME = 8;
constexpr std::size_t ADDED_SPEECH = 162;
constexpr std::size_t ADDED_FANFARE = 228;
constexpr std::size_t ADDED_TEXT_LENGTH = 64;
constexpr std::array<Moved, 12> ADDED_FIELDS{{
    {.from = ADDED_NAME, .to = team::NAME, .size = NICK_SIZE},
    {.from = 25, .to = team::WORM_NAMES, .size = 8 * NICK_SIZE},
    {.from = 161, .to = 0x126, .size = 1},
    {.from = ADDED_SPEECH, .to = team::SPEECH, .size = 65},
    {.from = 227, .to = 0x96, .size = 1},
    {.from = ADDED_FANFARE, .to = team::FANFARE, .size = 65},
    {.from = 293, .to = 0x97, .size = 1},
    {.from = 294, .to = 0x123, .size = 1},
    {.from = 296, .to = 0x125, .size = 1},
    {.from = 300, .to = 0x127, .size = 0x400},
    {.from = 1324, .to = 0x527, .size = 0x154},
    {.from = 1664, .to = 0x67B, .size = 0x400},
}};
constexpr Moved ADDED_LAST{.from = 2688, .to = 0xA7B, .size = 0x300};
// The client's copies from the stored record into the add message.
constexpr std::array<Moved, 10> BROUGHT_FIELDS{{
    {.from = stored::NAME, .to = ADDED_NAME, .size = NICK_SIZE},
    {.from = stored::WORM_NAMES, .to = 25, .size = 8 * NICK_SIZE},
    {.from = stored::GRAVE, .to = 161, .size = 1},
    {.from = stored::SPEECH, .to = ADDED_SPEECH, .size = 65},
    {.from = stored::SPEECH_BUILT_IN, .to = 227, .size = 1},
    {.from = stored::FANFARE, .to = ADDED_FANFARE, .size = 65},
    {.from = stored::FANFARE_BUILT_IN, .to = 293, .size = 1},
    {.from = stored::FLAG_PALETTE, .to = 300, .size = 0x400},
    {.from = stored::FLAG_PIXELS, .to = 1324, .size = 0x154},
    {.from = stored::GRAVE_PALETTE, .to = 1664, .size = 0x400},
}};
constexpr Moved BROUGHT_LAST{.from = stored::GRAVE_PIXELS, .to = 2688, .size = 0x300};
constexpr std::size_t BROUGHT_PLACE = 294;
constexpr std::size_t BROUGHT_WEAPON = 296;
constexpr std::size_t TAKE_BACK_SIZE = 22;

constexpr std::size_t START_SIZE = 16;
constexpr std::size_t OLD_START_SIZE = 12;
constexpr std::int32_t START_WITHOUT_MAGIC_VERSION = 2;
constexpr std::int32_t LOWEST_START_VERSION = -4;
constexpr std::uint32_t START_VERSION_SPAN = 504;

constexpr std::size_t MAP_SIZE = 36;
constexpr std::size_t MAP_TEXT_AT = 2;
constexpr std::size_t MAP_FILE_AT = 8;
constexpr std::size_t MAP_CHUNK_AT = 16;

constexpr std::size_t CHAT_SIZE = 3;
constexpr std::size_t CHAT_FIELDS = 3;

constexpr std::size_t WORD_MESSAGE_SIZE = 8;
constexpr std::size_t RETURNED_ROWS_SIZE = 16;

std::vector<std::uint8_t> blank(Opcode opcode, std::size_t size) {
    std::vector<std::uint8_t> message(size);
    ByteWriter(message).u16(static_cast<std::uint16_t>(opcode));
    return message;
}

// strncpy: up to `count` bytes of `text`, stopping at a zero; the rest of
// the field stays zero.
void put_text(std::span<std::uint8_t> out, std::size_t at, std::string_view text, std::size_t count) {
    const auto end = std::ranges::find(text, '\0');
    const auto length = std::min(static_cast<std::size_t>(end - text.begin()), count);
    std::ranges::transform(text.substr(0, length), out.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

std::string as_text(std::span<const std::uint8_t> bytes) {
    std::string text;
    text.reserve(bytes.size());
    std::ranges::transform(bytes, std::back_inserter(text),
                           [](std::uint8_t letter) { return static_cast<char>(letter); });
    return text;
}

// The C string at `at` when a zero ends it within `length` bytes, the zero
// at `at + length` at the latest, and before the span's end. Callers check
// that `at` is within the span.
std::optional<std::string> text_at(std::span<const std::uint8_t> bytes, std::size_t at, std::size_t length) {
    const auto field = bytes.subspan(at, std::min(length + 1, bytes.size() - at));
    const auto end = std::ranges::find(field, std::uint8_t{0});
    if (end == field.end()) {
        return std::nullopt;
    }

    return as_text(std::span(field.begin(), end));
}

std::int32_t s32_at(std::span<const std::uint8_t> bytes, std::size_t at) { return ByteReader(bytes.subspan(at)).s32(); }

std::uint32_t u32_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return ByteReader(bytes.subspan(at)).u32();
}

void put_u32(std::span<std::uint8_t> bytes, std::size_t at, std::uint32_t value) {
    ByteWriter(bytes.subspan(at)).u32(value);
}

void put_s32(std::span<std::uint8_t> bytes, std::size_t at, std::int32_t value) {
    put_u32(bytes, at, static_cast<std::uint32_t>(value));
}

void put_bytes(std::span<std::uint8_t> bytes, std::size_t at, std::span<const std::uint8_t> values) {
    ByteWriter(bytes.subspan(at)).bytes(values);
}

std::uint32_t random_word(RandGenerator& random, std::uint32_t modulus, std::uint32_t floor) {
    const std::uint32_t high = random.next() << RAND_SHIFT;
    return ((high + random.next()) % modulus) + floor;
}

bool is_allowed_nick_letter(std::uint8_t letter) {
    constexpr std::uint8_t FIRST = 33;
    constexpr std::uint8_t COLON = 0x3A;
    constexpr std::uint8_t DEL = 0x7F;
    constexpr std::uint8_t BULLET = 0x95;
    constexpr std::uint8_t NO_BREAK_SPACE = 0xA0;
    constexpr std::uint8_t CURRENCY = 0xA4;
    constexpr std::uint8_t FIRST_REFUSED = 0xB5;
    constexpr std::uint8_t LAST_REFUSED = 0xBE;

    if (letter < FIRST || letter == COLON || letter == DEL || letter == BULLET || letter == NO_BREAK_SPACE ||
        letter == CURRENCY) {
        return false;
    }

    return letter < FIRST_REFUSED || letter > LAST_REFUSED;
}

}  // namespace

std::optional<Opcode> opcode_of(std::span<const std::uint8_t> message) {
    if (message.size() < OPCODE_SIZE) {
        return std::nullopt;
    }

    return static_cast<Opcode>(ByteReader(message).u16());
}

// The game's rand().
std::uint32_t RandGenerator::next() {
    state_ = (state_ * RAND_MULTIPLIER) + RAND_INCREMENT;
    return (state_ >> RAND_SHIFT) & RAND_MASK;
}

JoinBlock join_block(RandGenerator& random) {
    JoinBlock block{};
    block[0] = JOIN_VERSION_WORD;
    block[1] = JOIN_VERSION_WORD;
    block[2] = JOIN_THIRD_WORD;
    std::size_t at = 3;

    for (const std::uint32_t modulus : JOIN_MODULI) {
        block[at] = random_word(random, modulus, JOIN_FLOOR);
        ++at;
    }

    block[at] = random_word(random, JOIN_LAST_MODULUS, JOIN_LAST_FLOOR);
    return block;
}

std::vector<std::uint8_t> join_request(std::string_view nick, std::string_view game_id, const JoinBlock& block) {
    auto message = blank(Opcode::JOIN, JOIN_SIZE);
    put_text(message, JOIN_NICK, nick, NICK_COPIED);
    put_text(message, JOIN_GAME_ID, game_id, GAME_ID_COPIED);
    std::size_t at = JOIN_BLOCK_AT;

    for (const std::uint32_t word : block) {
        put_u32(message, at, word);
        at += sizeof(word);
    }

    return message;
}

// Opcode 5, the join dialog's answer to opcode 8
std::vector<std::uint8_t> player_info(const PlayerInfo& info) {
    auto message = blank(Opcode::PLAYER_INFO, PLAYER_INFO_SIZE);
    put_text(message, INFO_NICK, info.nick, NICK_COPIED);
    put_bytes(message, INFO_BLOB, info.blob);
    message[INFO_FLAG] = info.flag;
    put_text(message, INFO_LEAGUE, info.league, LEAGUE_COPIED);
    message[INFO_LEAGUE_BYTE] = info.league_byte;
    return message;
}

// Opcode 6, the join dialog's answer to opcode 7
std::vector<std::uint8_t> password_answer(std::string_view password) {
    auto message = blank(Opcode::PASSWORD, PASSWORD_MESSAGE_SIZE);
    put_text(message, OPCODE_SIZE, password, PASSWORD_SIZE);
    return message;
}

std::vector<std::uint8_t> ready_flag(const ReadyFlag& flag) {
    auto message = blank(Opcode::READY, READY_SIZE);
    put_s32(message, HEADER_SIZE, flag.ready);
    put_s32(message, HEADER_SIZE + sizeof(std::int32_t), flag.row);
    return message;
}

// The client lobby, opcode 15
Parsed<ReadyFlag> read_ready_flag(std::span<const std::uint8_t> message) {
    if (message.size() < READY_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    return ReadyFlag{.ready = s32_at(message, HEADER_SIZE), .row = s32_at(message, HEADER_SIZE + sizeof(std::int32_t))};
}

// The host's join handler, opcode 4
Parsed<JoinRequest> read_join_request(std::span<const std::uint8_t> message) {
    const bool old_build = message.size() == OLD_JOIN_SIZE;
    if (message.size() < JOIN_SIZE && !old_build) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    JoinRequest join{.nick = text_at(message, JOIN_NICK, ROW_NICK_LENGTH), .game_id = {}, .versions = std::nullopt};
    std::ranges::copy(message.subspan(JOIN_GAME_ID, JOIN_GAME_ID_COMPARED), join.game_id.begin());

    if (!old_build) {
        std::array<std::uint32_t, JOIN_VERSIONS> versions{};

        for (std::size_t word = 0; word < JOIN_VERSIONS; ++word) {
            versions.at(word) = u32_at(message, JOIN_BLOCK_AT + (word * sizeof(std::uint32_t)));
        }

        join.versions = versions;
    }

    return join;
}

bool same_game_id(const JoinRequest& join, std::string_view id) {
    for (std::size_t at = 0; at < join.game_id.size(); ++at) {
        const auto theirs = join.game_id.at(at);
        const auto ours = at < id.size() ? static_cast<std::uint8_t>(id[at]) : std::uint8_t{0};
        if (theirs != ours) {
            return false;
        }

        if (theirs == 0) {
            return true;
        }
    }

    return true;
}

// The host's join handler, opcode 5
Parsed<JoiningPlayer> read_joining_player(std::span<const std::uint8_t> message) {
    if (message.size() < PLAYER_INFO_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    JoiningPlayer player{.nick = text_at(message, INFO_NICK, ROW_NICK_LENGTH),
                         .blob = {},
                         .flag = static_cast<std::int8_t>(message[INFO_FLAG]),
                         .league = text_at(message, INFO_LEAGUE, INFO_LEAGUE_LENGTH),
                         .league_byte = message[INFO_LEAGUE_BYTE]};
    std::ranges::copy(message.subspan(INFO_BLOB, VERSION_BLOB_SIZE - 1), player.blob.begin());
    return player;
}

// The host's join handler, opcode 6
Parsed<std::optional<std::string>> read_password_answer(std::span<const std::uint8_t> message) {
    if (message.size() < PASSWORD_MESSAGE_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    return text_at(message, OPCODE_SIZE, PASSWORD_SIZE);
}

// The join dialog, opcode 8
Parsed<std::optional<std::int32_t>> read_accepted(std::span<const std::uint8_t> message) {
    if (message.size() < ACCEPTED_SIZE) {
        return std::optional<std::int32_t>{};
    }

    const std::int32_t version = s32_at(message, HEADER_SIZE);
    if (version < OLDEST_HOST_VERSION) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return std::optional<std::int32_t>{version};
}

std::vector<std::uint8_t> accepted(std::int32_t version) {
    auto message = blank(Opcode::ACCEPTED, ACCEPTED_SIZE);
    put_s32(message, HEADER_SIZE, version);
    return message;
}

std::string row_text(const PlayerRow& player, std::size_t offset) {
    return text_at(player, offset, player.size()).value_or(std::string{});
}

std::string team_text(const TeamData& data, std::size_t offset) {
    return text_at(data, offset, data.size()).value_or(std::string{});
}

// The nick check of logic version 121 and later, over its table of characters
bool nick_allowed(std::string_view nick) {
    return !nick.empty() && std::ranges::all_of(nick, [](char letter) {
        return is_allowed_nick_letter(static_cast<std::uint8_t>(letter));
    });
}

// The join dialog and the client lobby, opcode 11
bool row_valid(const PlayerRow& player, std::int32_t version) {
    if (player[row::PRESENT] == 0) {
        return true;
    }

    if (player[row::PRESENT] != 1 || player[row::LOADED] > 1 || player[row::READY] > 1) {
        return false;
    }

    const std::int32_t flag = s32_at(player, row::FLAG);
    if (flag < LOWEST_FLAG || flag > HIGHEST_FLAG) {
        return false;
    }

    const auto nick = text_at(player, row::NICK, ROW_NICK_LENGTH);
    if (!nick || !text_at(player, row::BLOB, ROW_BLOB_LENGTH) || !text_at(player, row::LEAGUE, ROW_LEAGUE_LENGTH)) {
        return false;
    }

    return version < NICK_CHECK_VERSION || nick_allowed(*nick);
}

// The join dialog, opcode 11
Parsed<PlayerList> read_player_list(std::span<const std::uint8_t> message, std::int32_t version) {
    if (message.size() < PLAYER_LIST_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    PlayerList list;
    list.own_row = s32_at(message, HEADER_SIZE);
    std::size_t at = LIST_ROWS;

    for (PlayerRow& player : list.rows) {
        std::ranges::copy(message.subspan(at, PLAYER_ROW_SIZE), player.begin());
        at += PLAYER_ROW_SIZE;
    }

    list.players = message[LIST_PLAYERS];
    list.unknown_1 = message[LIST_UNKNOWN];
    list.teams = message[LIST_TEAMS];
    const bool rows_fine =
        std::ranges::all_of(list.rows, [version](const PlayerRow& player) { return row_valid(player, version); });

    if (list.own_row < FIRST_PLAYER_ROW || list.own_row > LAST_PLAYER_ROW || list.players < 1 ||
        list.players > PLAYER_ROWS || list.teams > TEAM_SLOTS || !rows_fine) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return list;
}

std::vector<std::uint8_t> player_list(const PlayerList& list) {
    auto message = blank(Opcode::PLAYER_LIST, PLAYER_LIST_SIZE);
    put_s32(message, HEADER_SIZE, list.own_row);
    std::size_t at = LIST_ROWS;

    for (const PlayerRow& player : list.rows) {
        put_bytes(message, at, player);
        at += PLAYER_ROW_SIZE;
    }

    message[LIST_PLAYERS] = list.players;
    message[LIST_UNKNOWN] = list.unknown_1;
    message[LIST_TEAMS] = list.teams;
    return message;
}

// The join dialog, opcode 12
Parsed<TeamMessage> read_team(std::span<const std::uint8_t> message) {
    if (message.size() < TEAM_MESSAGE_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    TeamMessage result;
    const std::uint32_t slot = u32_at(message, HEADER_SIZE);
    std::ranges::copy(message.subspan(TEAM_AT, TEAM_DATA_SIZE), result.team.begin());
    const TeamData& data = result.team;
    const std::uint8_t worms = data[team::WORMS];
    if (slot >= TEAM_SLOTS || data[team::ACTIVE] != 1 || data[team::COLOUR] >= TEAM_SLOTS || worms < 1 || worms > 8 ||
        data[team::PASSIVE] > 1) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    if (!text_at(data, team::NAME, TEAM_NAME_LENGTH) || !text_at(data, team::SPEECH, ADDED_TEXT_LENGTH) ||
        !text_at(data, team::FANFARE, ADDED_TEXT_LENGTH)) {
        return std::unexpected(MessageError::BAD_TEXT);
    }

    result.slot = static_cast<std::int32_t>(slot);
    return result;
}

std::vector<std::uint8_t> team_message(const TeamMessage& message) {
    auto bytes = blank(Opcode::TEAM, TEAM_MESSAGE_SIZE);
    put_s32(bytes, HEADER_SIZE, message.slot);
    put_bytes(bytes, TEAM_AT, message.team);
    return bytes;
}

// The join dialog and the client lobby, opcode 13
Parsed<SchemeMessage> read_scheme(std::span<const std::uint8_t> message) {
    if (message.size() < SCHEME_MESSAGE_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto bytes = message.subspan(SCHEME_BYTES_AT);
    return SchemeMessage{.builtin = s32_at(message, HEADER_SIZE),
                         .modified = message[HEADER_SIZE + sizeof(std::int32_t)],
                         .bytes = {bytes.begin(), bytes.end()},
                         .length = message.size()};
}

std::vector<std::uint8_t> scheme_message(std::int32_t builtin, std::uint8_t modified,
                                         std::span<const std::uint8_t> bytes) {
    auto message = blank(Opcode::SCHEME, SCHEME_BYTES_AT + bytes.size());
    put_s32(message, HEADER_SIZE, builtin);
    message[HEADER_SIZE + sizeof(std::int32_t)] = modified;
    put_bytes(message, SCHEME_BYTES_AT, bytes);
    return message;
}

// The join dialog, opcode 31
Parsed<std::int32_t> read_builtin_scheme(std::span<const std::uint8_t> message) {
    if (message.size() < BUILTIN_MESSAGE_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::int32_t index = s32_at(message, HEADER_SIZE);
    if (index < FIRST_BUILTIN || index > LAST_BUILTIN) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return index;
}

std::vector<std::uint8_t> builtin_scheme(std::int32_t index) {
    auto message = blank(Opcode::BUILTIN_SCHEME, BUILTIN_MESSAGE_SIZE);
    put_s32(message, HEADER_SIZE, index);
    return message;
}

// The client lobby, opcode 14
Parsed<PlayerJoined> read_player_joined(std::span<const std::uint8_t> message) {
    if (message.size() < PLAYER_JOINED_READ) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto nick = text_at(message, JOINED_NICK, ROW_NICK_LENGTH);
    const auto league = text_at(message, JOINED_LEAGUE, ROW_LEAGUE_LENGTH);
    if (!nick || !league) {
        return std::unexpected(MessageError::BAD_TEXT);
    }

    PlayerJoined player{.nick = *nick,
                        .flag = static_cast<std::int8_t>(message[JOINED_FLAG]),
                        .machine = static_cast<std::int8_t>(message[JOINED_MACHINE]),
                        .league = *league,
                        .league_byte = message[JOINED_LEAGUE_BYTE]};
    std::ranges::copy(message.subspan(JOINED_BLOB, VERSION_BLOB_SIZE - 1), player.blob.begin());
    return player;
}

std::vector<std::uint8_t> player_joined(const PlayerJoined& player) {
    auto message = blank(Opcode::PLAYER_JOINED, PLAYER_JOINED_SIZE);
    put_text(message, JOINED_NICK, player.nick, NICK_COPIED);
    put_bytes(message, JOINED_BLOB, std::span(player.blob).first(VERSION_BLOB_SIZE - 1));
    message[JOINED_FLAG] = static_cast<std::uint8_t>(player.flag);
    message[JOINED_MACHINE] = static_cast<std::uint8_t>(player.machine);
    put_text(message, JOINED_LEAGUE, player.league, LEAGUE_COPIED);
    message[JOINED_LEAGUE_BYTE] = player.league_byte;
    return message;
}

// The client lobby, opcode 16
Parsed<std::string> read_team_removed(std::span<const std::uint8_t> message) {
    if (message.size() <= HEADER_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::size_t length = std::min(TEAM_NAME_LENGTH, message.size() - HEADER_SIZE - 1);
    const auto name = text_at(message, HEADER_SIZE, length);
    if (!name) {
        return std::unexpected(MessageError::BAD_TEXT);
    }

    return *name;
}

std::vector<std::uint8_t> team_removed(std::string_view name) {
    auto message = blank(Opcode::TEAM_REMOVED, HEADER_SIZE + NICK_SIZE);
    put_text(message, HEADER_SIZE, name, NICK_COPIED);
    return message;
}

// The client lobby, opcodes 17-21 and 29
Parsed<std::uint8_t> read_option(std::span<const std::uint8_t> message) {
    if (message.size() < OPTION_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    return message[HEADER_SIZE];
}

std::vector<std::uint8_t> option(Opcode which, std::uint8_t value) {
    auto message = blank(which, OPTION_SIZE);
    message[HEADER_SIZE] = value;
    return message;
}

// The host's six option messages: worm energy zero-extended, the others
// sign-extended
std::vector<std::uint8_t> host_option(Opcode which, std::uint8_t value) {
    auto message = blank(which, HEADER_SIZE + sizeof(std::int32_t));
    const std::int32_t word =
        which == Opcode::WORM_ENERGY ? std::int32_t{value} : std::int32_t{static_cast<std::int8_t>(value)};
    put_s32(message, HEADER_SIZE, word);
    return message;
}

// The option each opcode sets, as the client lobby picks it.
std::optional<std::size_t> option_offset(Opcode which) {
    constexpr std::size_t ROUND_TIME = 0x17;
    constexpr std::size_t TURN_TIME = 0x16;
    constexpr std::size_t WINS = 0x18;
    constexpr std::size_t WORM_SELECT = 0x09;
    constexpr std::size_t WORM_ENERGY = 0x15;
    constexpr std::size_t WORM_PLACEMENT = 0x14;

    if (which == Opcode::ROUND_TIME) {
        return ROUND_TIME;
    }

    if (which == Opcode::TURN_TIME) {
        return TURN_TIME;
    }

    if (which == Opcode::NUMBER_OF_WINS) {
        return WINS;
    }

    if (which == Opcode::WORM_SELECT) {
        return WORM_SELECT;
    }

    if (which == Opcode::WORM_ENERGY) {
        return WORM_ENERGY;
    }

    if (which == Opcode::WORM_PLACEMENT) {
        return WORM_PLACEMENT;
    }

    return std::nullopt;
}

// The client lobby, opcodes 22, 23, 24 and 50
Parsed<TeamStep> read_team_step(std::span<const std::uint8_t> message) {
    if (message.size() < TEAM_STEP_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::uint32_t slot = u32_at(message, HEADER_SIZE);
    if (slot >= TEAM_SLOTS) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return TeamStep{.slot = slot, .step = s32_at(message, HEADER_SIZE + sizeof(std::uint32_t))};
}

std::vector<std::uint8_t> team_step(Opcode which, const TeamStep& step) {
    auto message = blank(which, TEAM_STEP_SIZE);
    put_u32(message, HEADER_SIZE, step.slot);
    put_s32(message, HEADER_SIZE + sizeof(std::uint32_t), step.step);
    return message;
}

// The client lobby, opcode 25
Parsed<std::int32_t> read_player_left(std::span<const std::uint8_t> message) {
    if (message.size() < PLAYER_LEFT_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::int32_t row = s32_at(message, HEADER_SIZE);
    if (row < FIRST_PLAYER_ROW || row > LAST_PLAYER_ROW) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return row;
}

std::vector<std::uint8_t> player_left(std::int32_t row) {
    auto message = blank(Opcode::PLAYER_LEFT, PLAYER_LEFT_SIZE);
    put_s32(message, HEADER_SIZE, row);
    return message;
}

// The client lobby, opcode 26
Parsed<TeamAdded> read_team_added(std::span<const std::uint8_t> message) {
    if (message.size() < TEAM_ADDED_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto name = text_at(message, ADDED_NAME, TEAM_NAME_LENGTH);
    if (!name || !text_at(message, ADDED_SPEECH, ADDED_TEXT_LENGTH) ||
        !text_at(message, ADDED_FANFARE, ADDED_TEXT_LENGTH)) {
        return std::unexpected(MessageError::BAD_TEXT);
    }

    return TeamAdded{.owner = s32_at(message, ADDED_OWNER), .name = *name, .bytes = {message.begin(), message.end()}};
}

std::vector<std::uint8_t> team_added(std::int32_t owner, const TeamData& data) {
    auto message = blank(Opcode::TEAM_ADDED, TEAM_ADDED_SIZE);
    put_s32(message, ADDED_OWNER, owner);

    for (const Moved& field : ADDED_FIELDS) {
        put_bytes(message, field.from, std::span(data).subspan(field.to, field.size));
    }

    put_bytes(message, ADDED_LAST.from, std::span(data).subspan(ADDED_LAST.to, ADDED_LAST.size));
    return message;
}

std::vector<std::uint8_t> bring_team(std::int32_t owner, std::uint8_t place, const StoredTeam& team) {
    auto message = blank(Opcode::TEAM_ADDED, TEAM_ADDED_SIZE);
    put_s32(message, ADDED_OWNER, owner);

    for (const Moved& field : BROUGHT_FIELDS) {
        put_bytes(message, field.to, std::span(team).subspan(field.from, field.size));
    }

    put_bytes(message, BROUGHT_LAST.to, std::span(team).subspan(BROUGHT_LAST.from, BROUGHT_LAST.size));
    ByteWriter(std::span(message).subspan(BROUGHT_PLACE)).u16(place);
    put_s32(message, BROUGHT_WEAPON, static_cast<std::int8_t>(team[stored::TEAM_WEAPON]));
    return message;
}

std::vector<std::uint8_t> take_back_team(std::string_view name) {
    auto message = blank(Opcode::TEAM_REMOVED, TAKE_BACK_SIZE);
    put_text(message, HEADER_SIZE, name, NICK_COPIED);
    return message;
}

// The client lobby, opcode 26
TeamData team_from_added(std::span<const std::uint8_t> message, std::int8_t colour, std::uint8_t worms) {
    TeamData data{};
    data[team::OWNER] = message[ADDED_OWNER];
    data[team::COLOUR] = static_cast<std::uint8_t>(colour);

    for (const Moved& field : ADDED_FIELDS) {
        std::ranges::copy(message.subspan(field.from, field.size),
                          data.begin() + static_cast<std::ptrdiff_t>(field.to));
    }

    std::ranges::copy(message.subspan(ADDED_LAST.from, ADDED_LAST.size),
                      data.begin() + static_cast<std::ptrdiff_t>(ADDED_LAST.to));
    data[team::WORMS] = worms;
    data[team::ACTIVE] = 1;
    return data;
}

// The client lobby, opcode 28
Parsed<StartGame> read_start(std::span<const std::uint8_t> message, std::int32_t version) {
    const bool old_start = message.size() == OLD_START_SIZE && version < START_WITHOUT_MAGIC_VERSION;
    if (message.size() < START_SIZE && !old_start) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    StartGame start{.seed = s32_at(message, HEADER_SIZE), .logic_version = std::nullopt};

    if (message.size() < START_SIZE || u32_at(message, HEADER_SIZE + sizeof(std::int32_t)) != START_MAGIC) {
        return start;
    }

    const std::int32_t logic = s32_at(message, START_SIZE - sizeof(std::int32_t));

    // WA.exe's unsigned compare of logic + 4, wrapping as the 32-bit sum does.
    if (static_cast<std::uint32_t>(logic) - static_cast<std::uint32_t>(LOWEST_START_VERSION) > START_VERSION_SPAN) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    start.logic_version = logic;
    return start;
}

std::vector<std::uint8_t> start_game(const StartGame& start) {
    auto message = blank(Opcode::START, start.logic_version ? START_SIZE : OLD_START_SIZE);
    put_s32(message, HEADER_SIZE, start.seed);

    if (start.logic_version) {
        put_u32(message, HEADER_SIZE + sizeof(std::int32_t), START_MAGIC);
        put_s32(message, START_SIZE - sizeof(std::int32_t), *start.logic_version);
    }

    return message;
}

// The client lobby, opcode 32
Parsed<MapDescriptor> read_map(std::span<const std::uint8_t> message) {
    if (message.size() < MAP_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto text = text_at(message, MAP_TEXT_AT, MAP_TEXT_LENGTH);
    if (!text) {
        return std::unexpected(MessageError::BAD_TEXT);
    }

    MapDescriptor map{.text = *text};
    std::ranges::copy(message.subspan(MAP_TEXT_AT, map.bytes.size()), map.bytes.begin());
    return map;
}

std::vector<std::uint8_t> map_descriptor(const MapBytes& bytes) {
    auto message = blank(Opcode::MAP, MAP_SIZE);
    put_bytes(message, MAP_TEXT_AT, bytes);
    return message;
}

MapBytes named_map(std::string_view name, bool cavern) {
    MapBytes bytes{};
    put_text(bytes, 0, name, MAP_TEXT_LENGTH);
    bytes.back() = cavern ? 1 : 0;
    return bytes;
}

std::string map_text(const MapBytes& bytes) {
    const auto text = std::span(bytes).first(MAP_TEXT_LENGTH);
    return as_text(std::span(text.begin(), std::ranges::find(text, std::uint8_t{0})));
}

// The client lobby, opcode 33
Parsed<std::vector<std::uint8_t>> read_map_file(std::span<const std::uint8_t> message) {
    if (message.size() < MAP_FILE_AT) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::int32_t length = s32_at(message, HEADER_SIZE);
    if (length < 0) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    if (message.size() - MAP_FILE_AT < static_cast<std::size_t>(length)) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto data = message.subspan(MAP_FILE_AT, static_cast<std::size_t>(length));
    return std::vector<std::uint8_t>(data.begin(), data.end());
}

std::vector<std::uint8_t> map_file(std::span<const std::uint8_t> data) {
    auto message = blank(Opcode::MAP_FILE, MAP_FILE_AT + data.size());
    put_u32(message, HEADER_SIZE, static_cast<std::uint32_t>(data.size()));
    put_bytes(message, MAP_FILE_AT, data);
    return message;
}

// The client lobby, opcode 43
Parsed<MapChunk> read_map_chunk(std::span<const std::uint8_t> message) {
    if (message.size() < MAP_CHUNK_AT) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    MapChunk chunk{.total = s32_at(message, HEADER_SIZE), .offset = s32_at(message, HEADER_SIZE + 4), .data = {}};
    const std::int32_t length = s32_at(message, HEADER_SIZE + 8);
    if (length < 0 || chunk.total < length ||
        static_cast<std::uint32_t>(chunk.offset) > static_cast<std::uint32_t>(chunk.total - length)) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    if (message.size() - MAP_CHUNK_AT < static_cast<std::size_t>(length)) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto data = message.subspan(MAP_CHUNK_AT, static_cast<std::size_t>(length));
    chunk.data.assign(data.begin(), data.end());
    return chunk;
}

std::vector<std::uint8_t> map_chunk(std::int32_t total, std::int32_t offset, std::span<const std::uint8_t> data) {
    auto message = blank(Opcode::MAP_CHUNK, MAP_CHUNK_AT + data.size());
    put_s32(message, HEADER_SIZE, total);
    put_s32(message, HEADER_SIZE + 4, offset);
    put_u32(message, HEADER_SIZE + 8, static_cast<std::uint32_t>(data.size()));
    put_bytes(message, MAP_CHUNK_AT, data);
    return message;
}

// The client lobby, opcode 0, and the chat line split at its ':'
Parsed<ChatLine> read_chat(std::span<const std::uint8_t> message) {
    if (message.size() < CHAT_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto body = message.subspan(OPCODE_SIZE, message.size() - OPCODE_SIZE - 1);
    const std::string line = as_text(std::span(body.begin(), std::ranges::find(body, std::uint8_t{0})));
    ChatLine chat{.type = {}, .from = {}, .to = {}, .text = line, .split = false};
    std::array<std::size_t, CHAT_FIELDS> colons{};
    std::size_t from = 0;
    for (std::size_t& colon : colons) {
        colon = line.find(':', from);

        if (colon == std::string::npos) {
            return chat;
        }

        from = colon + 1;
    }

    chat.type = line.substr(0, colons[0]);
    chat.from = line.substr(colons[0] + 1, colons[1] - colons[0] - 1);
    chat.to = line.substr(colons[1] + 1, colons[2] - colons[1] - 1);
    chat.text = line.substr(colons[2] + 1);
    chat.split = true;
    return chat;
}

std::vector<std::uint8_t> chat(std::string_view line) {
    auto message = blank(Opcode::CHAT, OPCODE_SIZE + line.size() + 1);
    put_text(message, OPCODE_SIZE, line, line.size());
    return message;
}

std::vector<std::uint8_t> bare(Opcode opcode) { return blank(opcode, OPCODE_SIZE); }

std::vector<std::uint8_t> wormhead_greeting(std::span<const std::uint8_t> rules) {
    auto message = blank(Opcode::WORMHEAD_GREETING, HEADER_SIZE + rules.size());
    std::ranges::copy(rules, std::next(message.begin(), static_cast<std::ptrdiff_t>(HEADER_SIZE)));
    return message;
}

Parsed<std::vector<std::uint8_t>> read_wormhead_greeting(std::span<const std::uint8_t> message) {
    if (message.size() <= HEADER_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const auto rules = message.subspan(HEADER_SIZE);
    return std::vector<std::uint8_t>(rules.begin(), rules.end());
}

std::vector<std::uint8_t> wormhead_rejoin(const Seat& seat) {
    auto message = blank(Opcode::WORMHEAD_REJOIN, REJOIN_SIZE);
    put_s32(message, HEADER_SIZE, seat.row);
    put_u32(message, HEADER_SIZE + sizeof(std::int32_t), seat.token);
    return message;
}

Parsed<Seat> read_wormhead_rejoin(std::span<const std::uint8_t> message) {
    if (message.size() < REJOIN_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    return Seat{.row = s32_at(message, HEADER_SIZE), .token = u32_at(message, HEADER_SIZE + sizeof(std::int32_t))};
}

std::vector<std::uint8_t> wormhead_point(const PointPiece& piece) {
    auto message = blank(Opcode::WORMHEAD_POINT, POINT_HEADER_SIZE + piece.bytes.size());
    put_u32(message, HEADER_SIZE, piece.total);
    put_u32(message, HEADER_SIZE + sizeof(std::uint32_t), piece.offset);
    std::ranges::copy(piece.bytes, std::next(message.begin(), static_cast<std::ptrdiff_t>(POINT_HEADER_SIZE)));
    return message;
}

Parsed<PointPiece> read_wormhead_point(std::span<const std::uint8_t> message) {
    if (message.size() < POINT_HEADER_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    const std::span<const std::uint8_t> bytes = message.subspan(POINT_HEADER_SIZE);
    PointPiece piece{.total = u32_at(message, HEADER_SIZE),
                     .offset = u32_at(message, HEADER_SIZE + sizeof(std::uint32_t)),
                     .bytes = {bytes.begin(), bytes.end()}};
    if (piece.total > MOST_POINT_BYTES || piece.offset > piece.total ||
        piece.bytes.size() > piece.total - piece.offset) {
        return std::unexpected(MessageError::OUT_OF_RANGE);
    }

    return piece;
}

// The end screen's and the match-over screen's word messages, the client's and
// the host's
std::vector<std::uint8_t> word_message(Opcode opcode, std::int32_t word) {
    auto message = blank(opcode, WORD_MESSAGE_SIZE);
    put_s32(message, HEADER_SIZE, word);
    return message;
}

// The host's end screen, opcode 37
Parsed<std::int32_t> read_word_message(std::span<const std::uint8_t> message) {
    if (message.size() < WORD_MESSAGE_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    return s32_at(message, HEADER_SIZE);
}

// The end screen and the match-over screen, opcode 38
Parsed<ReturnedRows> read_returned_rows(std::span<const std::uint8_t> message) {
    if (message.size() < RETURNED_ROWS_SIZE) {
        return std::unexpected(MessageError::TOO_SHORT);
    }

    ReturnedRows rows{};
    std::ranges::copy(message.subspan(OPCODE_SIZE, PLAYER_ROWS), rows.begin());
    return rows;
}

// The host's match-over screen
std::vector<std::uint8_t> returned_rows(const ReturnedRows& rows) {
    auto message = blank(Opcode::RETURNED_ROWS, RETURNED_ROWS_SIZE);
    std::ranges::copy(rows, std::next(message.begin(), static_cast<std::ptrdiff_t>(OPCODE_SIZE)));
    return message;
}

}  // namespace wh::protocol::lobby
