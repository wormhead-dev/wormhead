// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby: every lobby message's layout, and what its reader
// refuses.
#include <wh/protocol/framing.hh>
#include <wh/protocol/lobby/messages.hh>

#include <support/bytes_text.hh>
#include <support/lobby.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <expected>
#include <limits>
#include <string>
#include <string_view>

namespace lobby = wh::protocol::lobby;
using lobby::MessageError;
using lobby::Opcode;
using wh::protocol::test::Bytes;
using wh::protocol::test::hex;
using wh::protocol::test::map_name;

namespace {

void put_u32(Bytes& bytes, std::size_t at, std::uint32_t value) {
    for (std::size_t index = 0; index < 4; ++index) {
        bytes[at + index] = static_cast<std::uint8_t>(value >> (8 * index));
    }
}

std::uint32_t u32_at(const Bytes& bytes, std::size_t at) {
    std::uint32_t value = 0;

    for (std::size_t index = 0; index < 4; ++index) {
        value |= static_cast<std::uint32_t>(bytes[at + index]) << (8 * index);
    }

    return value;
}

std::string text_at(const Bytes& bytes, std::size_t at) {
    std::string text;

    for (std::size_t index = at; index < bytes.size() && bytes[index] != 0; ++index) {
        text.push_back(static_cast<char>(bytes[index]));
    }

    return text;
}

void put_text(lobby::PlayerRow& player, std::size_t at, std::string_view text) {
    std::ranges::transform(text, player.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

// A present row as the host writes it.
lobby::PlayerRow player_row(std::string_view nick) {
    lobby::PlayerRow player{};
    put_text(player, lobby::row::NICK, nick);
    player[lobby::row::FLAG] = 7;
    player[lobby::row::PRESENT] = 1;
    player[lobby::row::LOADED] = 1;
    return player;
}

lobby::TeamData team_data(std::string_view name) {
    lobby::TeamData data{};
    data[lobby::team::OWNER] = 2;
    data[lobby::team::COLOUR] = 3;
    std::ranges::transform(name, data.begin() + lobby::team::NAME,
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
    data[lobby::team::WORMS] = 4;
    data[lobby::team::ACTIVE] = 1;
    return data;
}

}  // namespace

TEST_CASE("an opcode needs two bytes", "[lobby][messages]") {
    CHECK_FALSE(lobby::opcode_of(hex("04")));
    CHECK(lobby::opcode_of(hex("1C 00")) == Opcode::START);
    CHECK(lobby::bare(Opcode::GAME_CLOSED) == hex("1B 00"));
}

TEST_CASE("rand() is the game's", "[lobby][messages]") {
    lobby::RandGenerator random(1);
    CHECK(random.next() == 41);
    CHECK(random.next() == 18467);
    CHECK(random.next() == 6334);
}

TEST_CASE("the join block: the version three times and thirteen drawn numbers", "[lobby][messages]") {
    lobby::RandGenerator random(1);
    const lobby::JoinBlock block = lobby::join_block(random);

    CHECK(block[0] == 16000500);
    CHECK(block[1] == 16000500);
    CHECK(block[2] == 17000500);
    // ((41 << 16) + 18467) % 0xF42400 + 2000000.
    CHECK(block[3] == 4705443);

    for (std::size_t at = 4; at < 15; ++at) {
        CHECK(block[at] >= 2000000);
    }

    CHECK(block[15] >= 10000000);
    CHECK(block[15] < 50000000);
}

TEST_CASE("the join request: nick, game id and block", "[lobby][messages]") {
    lobby::JoinBlock block{};
    block[0] = 0x01020304;
    block[15] = 0xA0B0C0D0;
    const Bytes message = lobby::join_request("SeventeenLetters!", "1234567", block);

    REQUIRE(message.size() == 124);
    CHECK(message[0] == 4);
    CHECK(message[1] == 0);
    CHECK(text_at(message, 2) == "SeventeenLetters");
    CHECK(text_at(message, 19) == "1234567");
    CHECK(u32_at(message, 60) == 0x01020304);
    CHECK(u32_at(message, 120) == 0xA0B0C0D0);
}

TEST_CASE("a nick with a zero in it is cut there, as strncpy cuts it", "[lobby][messages]") {
    const Bytes message = lobby::join_request(std::string_view("ab\0cd", 5), std::string(50, 'x'), {});

    CHECK(text_at(message, 2) == "ab");
    CHECK(message[5] == 0);
    CHECK(text_at(message, 19) == std::string(39, 'x'));
    CHECK(message[58] == 0);
}

TEST_CASE("the player info", "[lobby][messages]") {
    lobby::VersionBlob blob{};
    blob[0] = 0x5E;
    blob[48] = 0x77;
    const Bytes message =
        lobby::player_info({.nick = "Worm", .blob = blob, .flag = 12, .league = "L", .league_byte = 5});

    REQUIRE(message.size() == 110);
    CHECK(message[0] == 5);
    CHECK(text_at(message, 2) == "Worm");
    CHECK(message[19] == 0x5E);
    CHECK(message[67] == 0x77);
    CHECK(message[68] == 12);
    CHECK(text_at(message, 69) == "L");
    CHECK(message[109] == 5);
}

TEST_CASE("the password answer", "[lobby][messages]") {
    const Bytes message = lobby::password_answer("seventeen letters");

    REQUIRE(message.size() == 20);
    CHECK(message[0] == 6);
    CHECK(text_at(message, 2) == "seventeen letter");
    CHECK(message[18] == 0);
    CHECK(message[19] == 0);
}

TEST_CASE("the ready flag", "[lobby][messages]") {
    const Bytes message = lobby::ready_flag({.ready = 1, .row = 3});

    CHECK(message == hex("0F 00 00 00 01 00 00 00 03 00 00 00"));
    CHECK(lobby::read_ready_flag(message) == lobby::ReadyFlag{.ready = 1, .row = 3});
    CHECK(lobby::read_ready_flag(hex("0F 00 00 00 01 00 00 00 03 00 00")).error() == MessageError::TOO_SHORT);
}

TEST_CASE("the join request as the host reads it", "[lobby][messages]") {
    lobby::JoinBlock block{};
    block[0] = 16000500;
    block[1] = 16000501;
    block[2] = 17000502;
    block[3] = 99;
    Bytes message = lobby::join_request("Worm", "extern", block);

    const lobby::JoinRequest join = lobby::read_join_request(message).value();
    CHECK(join.nick == "Worm");
    CHECK(join.versions == std::array<std::uint32_t, 3>{16000500, 16000501, 17000502});
    CHECK(lobby::same_game_id(join, "extern"));
    CHECK_FALSE(lobby::same_game_id(join, "exter"));
    CHECK_FALSE(lobby::same_game_id(join, "extern2"));
    CHECK_FALSE(lobby::same_game_id(join, ""));

    SECTION("an older build's 84 bytes carry no versions") {
        message.resize(lobby::OLD_JOIN_SIZE);
        const lobby::JoinRequest old = lobby::read_join_request(message).value();
        CHECK(old.nick == "Worm");
        CHECK_FALSE(old.versions.has_value());
    }

    SECTION("anything else under 124 bytes is refused") {
        message.resize(123);
        CHECK(lobby::read_join_request(message).error() == lobby::MessageError::TOO_SHORT);
        message.resize(85);
        CHECK(lobby::read_join_request(message).error() == lobby::MessageError::TOO_SHORT);
    }

    SECTION("a nick a zero does not end within 17 bytes is none") {
        std::fill_n(message.begin() + 2, 17, std::uint8_t{'x'});
        CHECK_FALSE(lobby::read_join_request(message).value().nick.has_value());
        message[18] = 0;
        CHECK(lobby::read_join_request(message).value().nick == std::string(16, 'x'));
    }

    SECTION("strncmp compares 40 bytes at most") {
        std::fill_n(message.begin() + 19, 41, std::uint8_t{'y'});
        const lobby::JoinRequest full = lobby::read_join_request(message).value();
        CHECK(lobby::same_game_id(full, std::string(40, 'y')));
        CHECK(lobby::same_game_id(full, std::string(45, 'y')));
        CHECK_FALSE(lobby::same_game_id(full, std::string(39, 'y')));
    }
}

TEST_CASE("the player info as the host reads it", "[lobby][messages]") {
    lobby::VersionBlob blob{};
    blob.fill(0x41);
    Bytes message = lobby::player_info({.nick = "Worm", .blob = blob, .flag = 12, .league = "L", .league_byte = 5});

    const lobby::JoiningPlayer player = lobby::read_joining_player(message).value();
    CHECK(player.nick == "Worm");
    // The host zeroes the blob's last byte before it reads the message.
    CHECK(player.blob[47] == 0x41);
    CHECK(player.blob[48] == 0);
    CHECK(player.flag == 12);
    CHECK(player.league == "L");
    CHECK(player.league_byte == 5);

    SECTION("the flag is a signed byte") {
        message[68] = 0xFF;
        CHECK(lobby::read_joining_player(message).value().flag == -1);
    }

    SECTION("a league text may end at the league byte") {
        std::fill_n(message.begin() + 69, 40, std::uint8_t{'z'});
        message[109] = 0;
        const lobby::JoiningPlayer long_league = lobby::read_joining_player(message).value();
        CHECK(long_league.league == std::string(40, 'z'));
        CHECK(long_league.league_byte == 0);
        message[109] = 'z';
        CHECK_FALSE(lobby::read_joining_player(message).value().league.has_value());
    }

    SECTION("a nick a zero does not end within 17 bytes is none") {
        std::fill_n(message.begin() + 2, 17, std::uint8_t{'x'});
        CHECK_FALSE(lobby::read_joining_player(message).value().nick.has_value());
    }

    SECTION("under 110 bytes is refused") {
        message.resize(109);
        CHECK(lobby::read_joining_player(message).error() == lobby::MessageError::TOO_SHORT);
    }
}

TEST_CASE("the password answer as the host reads it", "[lobby][messages]") {
    Bytes message = lobby::password_answer("secret");
    CHECK(lobby::read_password_answer(message).value() == "secret");
    CHECK(lobby::read_password_answer(lobby::password_answer(std::string(20, 'p'))).value() == std::string(16, 'p'));

    message[18] = 'x';
    std::fill_n(message.begin() + 2, 16, std::uint8_t{'p'});
    CHECK_FALSE(lobby::read_password_answer(message).value().has_value());

    message.resize(19);
    CHECK(lobby::read_password_answer(message).error() == lobby::MessageError::TOO_SHORT);
}

TEST_CASE("the host's accept carries its version from 8 bytes", "[lobby][messages]") {
    CHECK(lobby::accepted(500) == hex("08 00 00 00 F4 01 00 00"));
    CHECK(lobby::read_accepted(lobby::accepted(500)).value() == 500);
    CHECK(lobby::read_accepted(lobby::accepted(59)).value() == 59);
    CHECK_FALSE(lobby::read_accepted(hex("08 00 00 00 F4 01 00")).value().has_value());
    CHECK(lobby::read_accepted(lobby::accepted(58)).error() == MessageError::OUT_OF_RANGE);
}

TEST_CASE("the characters a nick may use", "[lobby][messages]") {
    CHECK(lobby::nick_allowed("Worm_[1]"));
    CHECK(lobby::nick_allowed("\xB4\xBF"));
    CHECK_FALSE(lobby::nick_allowed(""));
    CHECK_FALSE(lobby::nick_allowed("a b"));
    CHECK_FALSE(lobby::nick_allowed("a:b"));

    for (const char letter : {'\x7F', '\x95', '\xA0', '\xA4', '\xB5', '\xBE', '\x01'}) {
        CHECK_FALSE(lobby::nick_allowed(std::string(1, letter)));
    }
}

TEST_CASE("a player row's checks", "[lobby][messages]") {
    const lobby::PlayerRow good = player_row("Worm");
    CHECK(lobby::row_valid(good, 500));
    CHECK(lobby::row_valid(lobby::PlayerRow{}, 500));
    CHECK(lobby::row_text(good, lobby::row::NICK) == "Worm");

    auto broken = good;
    SECTION("present 2") { broken[lobby::row::PRESENT] = 2; }
    SECTION("loaded 2") { broken[lobby::row::LOADED] = 2; }
    SECTION("ready 2") { broken[lobby::row::READY] = 2; }
    SECTION("flag 0") { broken[lobby::row::FLAG] = 0; }
    SECTION("flag 51") { broken[lobby::row::FLAG] = 51; }
    SECTION("a nick of 17 letters") { put_text(broken, lobby::row::NICK, std::string(17, 'n')); }
    SECTION("a blob of 49 bytes") { std::fill_n(broken.begin() + lobby::row::BLOB, 49, std::uint8_t{1}); }
    SECTION("a league text of 41 bytes") { std::fill_n(broken.begin() + lobby::row::LEAGUE, 41, std::uint8_t{1}); }
    SECTION("a nick with a space, from version 121") {
        put_text(broken, lobby::row::NICK, "a b");
        CHECK(lobby::row_valid(broken, 120));
    }

    CHECK_FALSE(lobby::row_valid(broken, 500));
}

TEST_CASE("a row's text with no terminator reads empty", "[lobby][messages]") {
    lobby::PlayerRow player{};
    std::ranges::fill(player, std::uint8_t{'a'});
    CHECK(lobby::row_text(player, lobby::row::LEAGUE).empty());
}

TEST_CASE("the player list", "[lobby][messages]") {
    lobby::PlayerList list{.own_row = 2, .rows = {}, .players = 2, .unknown_1 = 9, .teams = 1};
    list.rows[0] = player_row("Host");
    list.rows[2] = player_row("Guest");
    const Bytes message = lobby::player_list(list);

    REQUIRE(message.size() == 1572);
    const auto read = lobby::read_player_list(message, 500);
    REQUIRE(read.has_value());
    CHECK(read->own_row == 2);
    CHECK(read->rows == list.rows);
    CHECK(read->players == 2);
    CHECK(read->unknown_1 == 9);
    CHECK(read->teams == 1);

    CHECK(lobby::read_player_list(std::span(message).first(1571), 500).error() == MessageError::TOO_SHORT);
    auto broken = list;
    SECTION("row 0 is the host's") { broken.own_row = 0; }
    SECTION("row 13 is past the table") { broken.own_row = 13; }
    SECTION("no players") { broken.players = 0; }
    SECTION("14 players") { broken.players = 14; }
    SECTION("7 teams") { broken.teams = 7; }
    SECTION("a bad row") { broken.rows[5][lobby::row::PRESENT] = 3; }

    CHECK(lobby::read_player_list(lobby::player_list(broken), 500).error() == MessageError::OUT_OF_RANGE);
}

TEST_CASE("a team", "[lobby][messages]") {
    const lobby::TeamMessage team{.slot = 5, .team = team_data("Bananas")};
    const Bytes message = lobby::team_message(team);

    REQUIRE(message.size() == 3460);
    const auto read = lobby::read_team(message);
    REQUIRE(read.has_value());
    CHECK(read->slot == 5);
    CHECK(read->team == team.team);
    CHECK(lobby::read_team(std::span(message).first(3459)).error() == MessageError::TOO_SHORT);
}

TEST_CASE("the team fields WA.exe checks", "[lobby][messages]") {
    lobby::TeamMessage team{.slot = 0, .team = team_data("Bananas")};
    MessageError error = MessageError::OUT_OF_RANGE;
    SECTION("slot 6") { team.slot = 6; }
    SECTION("not active") { team.team[lobby::team::ACTIVE] = 0; }
    SECTION("colour 6") { team.team[lobby::team::COLOUR] = 6; }
    SECTION("no worms") { team.team[lobby::team::WORMS] = 0; }
    SECTION("9 worms") { team.team[lobby::team::WORMS] = 9; }
    SECTION("its passive byte over 1") { team.team[lobby::team::PASSIVE] = 2; }
    SECTION("a name of 17 letters") {
        std::fill_n(team.team.begin() + lobby::team::NAME, 17, std::uint8_t{'n'});
        error = MessageError::BAD_TEXT;
    }

    SECTION("a speech bank name of 65 letters") {
        std::fill_n(team.team.begin() + lobby::team::SPEECH, 65, std::uint8_t{'s'});
        error = MessageError::BAD_TEXT;
    }

    SECTION("a grave name of 65 letters") {
        std::fill_n(team.team.begin() + lobby::team::FANFARE, 65, std::uint8_t{'g'});
        error = MessageError::BAD_TEXT;
    }

    CHECK(lobby::read_team(lobby::team_message(team)).error() == error);
}

TEST_CASE("the scheme message", "[lobby][messages]") {
    const Bytes body(300, 7);
    const Bytes message = lobby::scheme_message(4, 1, body);

    REQUIRE(message.size() == 309);
    const auto read = lobby::read_scheme(message);
    REQUIRE(read.has_value());
    CHECK(read->builtin == 4);
    CHECK(read->modified == 1);
    CHECK(read->bytes == body);
    CHECK(read->length == 309);
    CHECK(lobby::read_scheme(lobby::scheme_message(-1, 0, Bytes(218, 0))).error() == MessageError::TOO_SHORT);
}

TEST_CASE("the built-in scheme message", "[lobby][messages]") {
    CHECK(lobby::read_builtin_scheme(lobby::builtin_scheme(17)).value() == 17);
    CHECK(lobby::read_builtin_scheme(lobby::builtin_scheme(1)).value() == 1);
    CHECK(lobby::read_builtin_scheme(lobby::builtin_scheme(0)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_builtin_scheme(lobby::builtin_scheme(18)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_builtin_scheme(hex("1F 00 00 00 01 00 00")).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a player joined", "[lobby][messages]") {
    lobby::VersionBlob blob{};
    blob[0] = 1;
    blob[47] = 2;
    blob[48] = 3;
    const Bytes message = lobby::player_joined(
        {.nick = "Guest", .blob = blob, .flag = 9, .machine = -1, .league = std::string(39, 'l'), .league_byte = 4});

    REQUIRE(message.size() == 112);
    const auto read = lobby::read_player_joined(message);
    REQUIRE(read.has_value());
    CHECK(read->nick == "Guest");
    CHECK(read->blob[0] == 1);
    CHECK(read->blob[47] == 2);
    CHECK(read->blob[48] == 0);
    CHECK(read->flag == 9);
    CHECK(read->machine == -1);
    CHECK(read->league == std::string(39, 'l'));
    CHECK(read->league_byte == 4);
    CHECK(lobby::read_player_joined(std::span(message).first(111)).has_value());
    CHECK(lobby::read_player_joined(std::span(message).first(110)).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a player joined whose texts run on", "[lobby][messages]") {
    Bytes message = lobby::player_joined({});
    SECTION("the nick") { std::fill_n(message.begin() + 2, 17, std::uint8_t{'n'}); }
    SECTION("the league text into the league byte") { std::fill_n(message.begin() + 70, 41, std::uint8_t{'l'}); }

    CHECK(lobby::read_player_joined(message).error() == MessageError::BAD_TEXT);
}

TEST_CASE("a league text that ends at the league byte", "[lobby][messages]") {
    Bytes message = lobby::player_joined({});
    std::fill_n(message.begin() + 70, 40, std::uint8_t{'l'});
    CHECK(lobby::read_player_joined(message).value().league == std::string(40, 'l'));
}

TEST_CASE("a team removed, by name", "[lobby][messages]") {
    CHECK(lobby::read_team_removed(lobby::team_removed("Bananas")).value() == "Bananas");
    CHECK(lobby::read_team_removed(hex("10 00 00 00 41 00")).value() == "A");
    CHECK(lobby::read_team_removed(hex("10 00 00 00 00")).value().empty());
    CHECK(lobby::read_team_removed(hex("10 00 00 00")).error() == MessageError::TOO_SHORT);
    // The name must end within the message, and within 16 letters.
    CHECK(lobby::read_team_removed(hex("10 00 00 00 41 41")).error() == MessageError::BAD_TEXT);
    Bytes long_name = hex("10 00 00 00 18x41");
    long_name.push_back(0);
    CHECK(lobby::read_team_removed(long_name).error() == MessageError::BAD_TEXT);
}

TEST_CASE("the scheme options the host sets one at a time", "[lobby][messages]") {
    CHECK(lobby::option(Opcode::TURN_TIME, 45) == hex("12 00 00 00 2D"));
    CHECK(lobby::read_option(lobby::option(Opcode::TURN_TIME, 45)).value() == 45);
    CHECK(lobby::read_option(hex("12 00 00 00")).error() == MessageError::TOO_SHORT);
    CHECK(lobby::host_option(Opcode::TURN_TIME, 0xF6) == hex("12 00 00 00 F6 FF FF FF"));
    CHECK(lobby::host_option(Opcode::WORM_ENERGY, 0xC8) == hex("15 00 00 00 C8 00 00 00"));
    CHECK(lobby::read_option(lobby::host_option(Opcode::ROUND_TIME, 0x81)).value() == 0x81);

    CHECK(lobby::option_offset(Opcode::ROUND_TIME) == 0x17);
    CHECK(lobby::option_offset(Opcode::TURN_TIME) == 0x16);
    CHECK(lobby::option_offset(Opcode::NUMBER_OF_WINS) == 0x18);
    CHECK(lobby::option_offset(Opcode::WORM_SELECT) == 0x09);
    CHECK(lobby::option_offset(Opcode::WORM_ENERGY) == 0x15);
    CHECK(lobby::option_offset(Opcode::WORM_PLACEMENT) == 0x14);
    CHECK_FALSE(lobby::option_offset(Opcode::TEAM_COLOUR));
}

TEST_CASE("a team's step", "[lobby][messages]") {
    const Bytes message = lobby::team_step(Opcode::TEAM_WORMS, {.slot = 5, .step = -1});

    CHECK(message == hex("18 00 00 00 05 00 00 00 FF FF FF FF"));
    CHECK(lobby::read_team_step(message).value().step == -1);
    CHECK(lobby::read_team_step(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 6, .step = 1})).error() ==
          MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_team_step(std::span(message).first(11)).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a player left", "[lobby][messages]") {
    CHECK(lobby::read_player_left(lobby::player_left(12)).value() == 12);
    CHECK(lobby::read_player_left(lobby::player_left(0)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_player_left(lobby::player_left(13)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_player_left(hex("19 00 00 00 01 00 00")).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a team added goes through its compact form and back", "[lobby][messages]") {
    lobby::TeamData data = team_data("Bananas");

    for (std::size_t at = lobby::team::SPEECH; at < lobby::team::SPEECH + 10; ++at) {
        data[at] = 's';
    }

    data[0x96] = 0x96;
    data[0x97] = 0x97;
    data[lobby::team::WORM_NAMES + (std::size_t{17} * 7)] = 'w';
    data[0x123] = 0x23;
    data[0x125] = 0x25;
    data[0x126] = 0x26;
    data[0x127] = 0x27;
    data[0x527] = 0x28;
    data[0x67B] = 0x29;
    data[lobby::TEAM_DATA_SIZE - 1] = 0x2A;
    const Bytes message = lobby::team_added(-3, data);

    REQUIRE(message.size() == lobby::TEAM_ADDED_SIZE);
    const auto read = lobby::read_team_added(message);
    REQUIRE(read.has_value());
    CHECK(read->owner == -3);
    CHECK(read->name == "Bananas");
    const lobby::TeamData back = lobby::team_from_added(read->bytes, 4, 6);
    lobby::TeamData expected = data;
    expected[lobby::team::OWNER] = static_cast<std::uint8_t>(-3);
    expected[lobby::team::COLOUR] = 4;
    expected[lobby::team::WORMS] = 6;
    CHECK(back == expected);

    CHECK(lobby::read_team_added(std::span(message).first(3455)).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a team added whose names run on", "[lobby][messages]") {
    Bytes message = lobby::team_added(1, team_data("Bananas"));
    SECTION("the name") { std::fill_n(message.begin() + 8, 17, std::uint8_t{'n'}); }
    SECTION("the speech bank") { std::fill_n(message.begin() + 162, 65, std::uint8_t{'s'}); }
    SECTION("the grave") { std::fill_n(message.begin() + 228, 65, std::uint8_t{'g'}); }

    CHECK(lobby::read_team_added(message).error() == MessageError::BAD_TEXT);
}

TEST_CASE("the start", "[lobby][messages]") {
    const Bytes message = lobby::start_game({.seed = 77, .logic_version = 500});

    CHECK(message == hex("1C 00 00 00 4D 00 00 00 47 53 41 57 F4 01 00 00"));
    CHECK(lobby::read_start(message, 500).value() == lobby::StartGame{.seed = 77, .logic_version = 500});
    CHECK(lobby::read_start(lobby::start_game({.seed = 1, .logic_version = -4}), 500).value().logic_version == -4);
    CHECK(lobby::read_start(lobby::start_game({.seed = 1, .logic_version = -5}), 500).error() ==
          MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_start(lobby::start_game({.seed = 1, .logic_version = 501}), 500).error() ==
          MessageError::OUT_OF_RANGE);
    // Versions far out of range wrap in WA.exe's unsigned compare: the
    // fuzzer's input with logic 0x7FFFFFFF, and the lowest word.
    CHECK(lobby::read_start(hex("00 FF C0 FF 2F FF FF FF 47 53 41 57 FF FF FF 7F FF A4 FF FF FF FF FF FF FF FF FF F7 "
                                "FF FF FF FF FF FF FF 00"),
                            500)
              .error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_start(lobby::start_game({.seed = 1, .logic_version = std::numeric_limits<std::int32_t>::max()}),
                            500)
              .error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_start(lobby::start_game({.seed = 1, .logic_version = std::numeric_limits<std::int32_t>::min()}),
                            500)
              .error() == MessageError::OUT_OF_RANGE);

    // Without the magic: no version; 12 bytes only from a client under 2.
    Bytes no_magic = message;
    no_magic[8] = 0;
    CHECK_FALSE(lobby::read_start(no_magic, 500).value().logic_version);
    const Bytes old = lobby::start_game({.seed = 5, .logic_version = std::nullopt});
    REQUIRE(old.size() == 12);
    CHECK(lobby::read_start(old, 1).value().seed == 5);
    CHECK(lobby::read_start(old, 2).error() == MessageError::TOO_SHORT);
    CHECK(lobby::read_start(std::span(message).first(13), 1).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a generated map's descriptor", "[lobby][messages]") {
    auto bytes = map_name(std::string(32, 'm'));
    const Bytes message = lobby::map_descriptor(bytes);

    REQUIRE(message.size() == 36);
    const auto read = lobby::read_map(message);
    REQUIRE(read.has_value());
    CHECK(read->text == std::string(32, 'm'));
    CHECK(read->bytes == bytes);
    CHECK(lobby::read_map(std::span(message).first(35)).error() == MessageError::TOO_SHORT);
    bytes[32] = 'm';
    CHECK(lobby::read_map(lobby::map_descriptor(bytes)).error() == MessageError::BAD_TEXT);
}

TEST_CASE("a map of the map library as its descriptor names it", "[lobby][messages]") {
    const lobby::MapBytes island = lobby::named_map("Island", false);
    CHECK(lobby::map_text(island) == "Island");
    CHECK(island.back() == 0);
    CHECK(lobby::named_map("Tech", true).back() == 1);

    // Cut to 32 bytes, its zero after them; a zero in the name ends it.
    const lobby::MapBytes long_name = lobby::named_map(std::string(40, 'x'), false);
    CHECK(lobby::map_text(long_name) == std::string(32, 'x'));
    CHECK(long_name[32] == 0);
    CHECK(lobby::map_text(lobby::named_map(std::string_view("Ho\0rny", 6), false)) == "Ho");

    // Bytes with no zero in them: the name is the first 32.
    lobby::MapBytes unended{};
    unended.fill('m');
    CHECK(lobby::map_text(unended) == std::string(32, 'm'));
}

TEST_CASE("a whole map file", "[lobby][messages]") {
    const Bytes data{1, 2, 3};
    const Bytes message = lobby::map_file(data);

    CHECK(message == hex("21 00 00 00 03 00 00 00 01 02 03"));
    CHECK(lobby::read_map_file(message).value() == data);
    CHECK(lobby::read_map_file(std::span(message).first(10)).error() == MessageError::TOO_SHORT);
    CHECK(lobby::read_map_file(std::span(message).first(7)).error() == MessageError::TOO_SHORT);
    CHECK(lobby::read_map_file(hex("21 00 00 00 FF FF FF FF")).error() == MessageError::OUT_OF_RANGE);
}

TEST_CASE("WORMHEAD's greeting carries the game's rules, and its answer is an opcode alone", "[lobby][messages]") {
    const Bytes message = lobby::wormhead_greeting(hex("01 02 03")).value();
    CHECK(message == hex("48 57 00 00 01 02 03"));
    CHECK(lobby::read_wormhead_greeting(message).value() == hex("01 02 03"));
    CHECK(lobby::bare(Opcode::WORMHEAD_ANSWER) == hex("49 57"));

    // A greeting holds at least one byte of rules, and its reserved word is
    // zero.
    CHECK(lobby::wormhead_greeting({}) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_greeting(hex("48 57 00 00")) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_greeting(hex("48 57")) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_greeting(hex("48 57 FF FF 01")) == std::unexpected(MessageError::OUT_OF_RANGE));
}

TEST_CASE("a WORMHEAD greeting fits the lobby receive buffer with both headers", "[lobby][messages]") {
    namespace framing = wh::protocol::framing;
    constexpr std::size_t GREETING_HEADER = 4;
    Bytes rules(lobby::MAX_MESSAGE_SIZE - framing::HEADER_SIZE - GREETING_HEADER, 1);
    Bytes message = lobby::wormhead_greeting(rules).value();
    CHECK(framing::frame(framing::Channel::LOBBY, message).size() == lobby::MAX_MESSAGE_SIZE);
    CHECK(lobby::read_wormhead_greeting(message).value() == rules);

    rules.push_back(1);
    message.push_back(1);
    CHECK(lobby::wormhead_greeting(rules) == std::unexpected(MessageError::OUT_OF_RANGE));
    CHECK(lobby::read_wormhead_greeting(message) == std::unexpected(MessageError::OUT_OF_RANGE));
}

TEST_CASE("WORMHEAD rules updates share the greeting header and size limits", "[lobby][messages]") {
    namespace framing = wh::protocol::framing;
    constexpr std::size_t UPDATE_HEADER = 4;
    const Bytes message = lobby::wormhead_rules_update(hex("01 02 03")).value();
    CHECK(message == hex("4A 57 00 00 01 02 03"));
    CHECK(lobby::read_wormhead_rules(message).value() == hex("01 02 03"));
    CHECK(lobby::bare(Opcode::WORMHEAD_RULES_ANSWER) == hex("4B 57"));

    CHECK(lobby::wormhead_rules_update({}) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_rules(hex("4A 57 00 00")) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_rules(hex("4A 57")) == std::unexpected(MessageError::TOO_SHORT));
    CHECK(lobby::read_wormhead_rules(hex("4A 57 FF FF 01")) == std::unexpected(MessageError::OUT_OF_RANGE));

    Bytes rules(lobby::MAX_MESSAGE_SIZE - framing::HEADER_SIZE - UPDATE_HEADER, 2);
    Bytes largest = lobby::wormhead_rules_update(rules).value();
    CHECK(framing::frame(framing::Channel::LOBBY, largest).size() == lobby::MAX_MESSAGE_SIZE);
    CHECK(lobby::read_wormhead_rules(largest).value() == rules);

    rules.push_back(2);
    largest.push_back(2);
    CHECK(lobby::wormhead_rules_update(rules) == std::unexpected(MessageError::OUT_OF_RANGE));
    CHECK(lobby::read_wormhead_rules(largest) == std::unexpected(MessageError::OUT_OF_RANGE));
}

TEST_CASE("a piece of a map file", "[lobby][messages]") {
    const Bytes data{1, 2, 3};
    const Bytes message = lobby::map_chunk(10, 7, data);

    CHECK(message == hex("2B 00 00 00 0A 00 00 00 07 00 00 00 03 00 00 00 01 02 03"));
    const auto read = lobby::read_map_chunk(message);
    REQUIRE(read.has_value());
    CHECK(read->total == 10);
    CHECK(read->offset == 7);
    CHECK(read->data == data);

    CHECK(lobby::read_map_chunk(std::span(message).first(18)).error() == MessageError::TOO_SHORT);
    CHECK(lobby::read_map_chunk(std::span(message).first(15)).error() == MessageError::TOO_SHORT);
    CHECK(lobby::read_map_chunk(lobby::map_chunk(10, 8, data)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_map_chunk(lobby::map_chunk(2, 0, data)).error() == MessageError::OUT_OF_RANGE);
    CHECK(lobby::read_map_chunk(lobby::map_chunk(10, -1, data)).error() == MessageError::OUT_OF_RANGE);
    Bytes negative = message;
    put_u32(negative, 12, 0xFFFFFFFF);
    CHECK(lobby::read_map_chunk(negative).error() == MessageError::OUT_OF_RANGE);
}

TEST_CASE("a chat line", "[lobby][messages]") {
    const Bytes message = lobby::chat("GRP:Host:All:hello: there");

    CHECK(message[0] == 0);
    CHECK(text_at(message, 2) == "GRP:Host:All:hello: there");
    const auto read = lobby::read_chat(message);
    REQUIRE(read.has_value());
    CHECK(read->split);
    CHECK(read->type == "GRP");
    CHECK(read->from == "Host");
    CHECK(read->to == "All");
    CHECK(read->text == "hello: there");

    const auto unsplit = lobby::read_chat(lobby::chat("A:B"));
    CHECK_FALSE(unsplit.value().split);
    CHECK(unsplit.value().text == "A:B");
    // The last byte is the terminator, whatever it holds.
    CHECK(lobby::read_chat(hex("00 00 41 42")).value().text == "A");
    CHECK(lobby::read_chat(hex("00 00")).error() == MessageError::TOO_SHORT);
}

TEST_CASE("a team brought from the player's store", "[lobby][messages]") {
    lobby::StoredTeam team{};
    for (std::size_t at = 0; at < team.size(); ++at) {
        team[at] = static_cast<std::uint8_t>((at * 7) + 1);
    }

    team[lobby::stored::TEAM_WEAPON] = 0xFE;
    const Bytes message = lobby::bring_team(1, 9, team);
    REQUIRE(message.size() == lobby::TEAM_ADDED_SIZE);
    CHECK(Bytes(message.begin(), message.begin() + 8) == hex("1A 00 00 00 01 00 00 00"));

    // The client's copies: message offset, record offset, length.
    struct Copy {
        std::size_t to;
        std::size_t from;
        std::size_t size;
    };

    constexpr std::array<Copy, 11> COPIES{{{8, 1, 17},
                                           {25, 18, 136},
                                           {161, 223, 1},
                                           {162, 155, 65},
                                           {227, 188, 1},
                                           {228, 189, 65},
                                           {293, 222, 1},
                                           {300, 2410, 1024},
                                           {1324, 3434, 340},
                                           {1664, 257, 1024},
                                           {2688, 1281, 768}}};

    for (const Copy& copy : COPIES) {
        INFO(copy.to);
        CHECK(std::equal(message.begin() + static_cast<std::ptrdiff_t>(copy.to),
                         message.begin() + static_cast<std::ptrdiff_t>(copy.to + copy.size),
                         team.begin() + static_cast<std::ptrdiff_t>(copy.from)));
    }

    // The place as a word, the team weapon widened with its sign.
    CHECK(Bytes(message.begin() + 294, message.begin() + 300) == hex("09 00 FE FF FF FF"));
}

TEST_CASE("a team taken back", "[lobby][messages]") {
    CHECK(lobby::take_back_team("Robaki") == hex("10 00 00 00 52 6F 62 61 6B 69 00 00 00 00 00 00 00 00 00 00 00 00"));
    CHECK(lobby::read_team_removed(lobby::take_back_team("Robaki")).value() == "Robaki");
}

TEST_CASE("the messages after a round: an opcode and a word, and the rows back", "[lobby][messages]") {
    CHECK(lobby::word_message(Opcode::ROUND_WINNER, -1) == hex("31 00 00 00 FF FF FF FF"));
    CHECK(lobby::word_message(Opcode::RETURNED, 3) == hex("25 00 00 00 03 00 00 00"));
    CHECK(lobby::read_word_message(lobby::word_message(Opcode::QUITTING, 7)).value() == 7);
    CHECK(lobby::read_word_message(hex("25 00 00 00 03 00 00")).error() == MessageError::TOO_SHORT);

    lobby::ReturnedRows rows{};
    rows[0] = 1;
    rows[12] = 1;
    CHECK(lobby::returned_rows(rows) == hex("26 00 01 00 00 00 00 00 00 00 00 00 00 00 01 00"));
    CHECK(lobby::read_returned_rows(lobby::returned_rows(rows)).value() == rows);
    CHECK(lobby::read_returned_rows(hex("26 00 01 00 00 00 00 00 00 00 00 00 00 00 01")).error() ==
          MessageError::TOO_SHORT);
}
