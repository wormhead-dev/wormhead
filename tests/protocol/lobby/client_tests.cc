// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby::Client against a host played by the test, message by
// message as WA.exe's host sends them.
#include <wh/protocol/lobby/client.hh>

#include <support/bytes_text.hh>
#include <support/lobby.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lobby = wh::protocol::lobby;
using lobby::End;
using lobby::Opcode;
using lobby::Step;
using wh::protocol::test::Bytes;
using wh::protocol::test::chained_blob;
using wh::protocol::test::FakeSchemes;
using wh::protocol::test::framed;
using wh::protocol::test::hex;
using wh::protocol::test::messages_of;

namespace {

constexpr std::int32_t OWN_ROW = 1;
constexpr std::uint32_t SEED = 1234;

void put_text(std::span<std::uint8_t> bytes, std::size_t at, std::string_view text) {
    std::ranges::transform(text, bytes.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

lobby::PlayerRow player_row(std::string_view nick, const lobby::VersionBlob& blob) {
    lobby::PlayerRow player{};
    put_text(player, lobby::row::NICK, nick);
    std::ranges::copy(std::span(blob).first(48), player.begin() + lobby::row::BLOB);
    player[lobby::row::FLAG] = 1;
    player[lobby::row::PRESENT] = 1;
    player[lobby::row::LOADED] = 1;
    return player;
}

// A host blob that says logic version `version` (a 3.8.1 host's says 500).
lobby::VersionBlob host_blob(std::uint16_t version) {
    return chained_blob(hex(std::format("02 00 7C 04 02 03 {:02X} {:02X}", version & 0xFF, version >> 8)));
}

lobby::PlayerList player_list(const lobby::VersionBlob& host = lobby::encode_version_info({})) {
    lobby::PlayerList list{.own_row = OWN_ROW, .rows = {}, .players = 2, .unknown_1 = 0, .teams = 1};
    list.rows[0] = player_row("Host", host);
    list.rows[OWN_ROW] = player_row("Me", lobby::encode_version_info({}));
    return list;
}

lobby::TeamData team_data(std::string_view name, std::int8_t owner, std::uint8_t colour = 3) {
    lobby::TeamData data{};
    data[lobby::team::OWNER] = static_cast<std::uint8_t>(owner);
    data[lobby::team::COLOUR] = colour;
    put_text(data, lobby::team::NAME, name);
    data[lobby::team::WORMS] = 4;
    data[lobby::team::ACTIVE] = 1;
    return data;
}

struct Join {
    std::int32_t version = 500;
    lobby::PlayerList list = player_list();
    std::vector<lobby::TeamMessage> teams{{.slot = 0, .team = team_data("Host team", 0)}};
    Bytes scheme = lobby::builtin_scheme(5);
};

class Session {
public:
    explicit Session(lobby::JoinOptions options = {.nick = "Me",
                                                   .game_id = "42",
                                                   .password = std::nullopt,
                                                   .flag = 1,
                                                   .version = {},
                                                   .seed = SEED})
        : client(std::move(options), schemes, 0) {}

    void host(const Bytes& message, lobby::Milliseconds now = 1) { client.received(framed(message), now); }

    std::vector<Bytes> sent() { return messages_of(client.take_outgoing()); }

    // Up to the lobby, the join's own messages taken.
    void join(const Join& join = {}) {
        client.connected(0);
        host(lobby::accepted(join.version));
        host(lobby::player_list(join.list));

        for (const auto& team : join.teams) {
            host(lobby::team_message(team));
        }

        host(join.scheme);
        sent();
    }

    // Pressing ready and the host's echo.
    void ready_up() {
        REQUIRE(client.press_ready());
        sent();
        host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
    }

    FakeSchemes schemes;
    lobby::Client client;
};

}  // namespace

TEST_CASE("a join, message by message", "[lobby][client]") {
    Session session;
    CHECK(session.client.step() == Step::CONNECTING);
    CHECK_FALSE(session.client.admitted());

    session.client.connected(5);
    CHECK(session.client.step() == Step::JOINING);
    lobby::RandGenerator random(SEED);
    CHECK(session.sent() == std::vector<Bytes>{lobby::join_request("Me", "42", lobby::join_block(random))});

    session.host(lobby::accepted(500));
    CHECK(session.client.version() == 500);
    const Bytes info = lobby::player_info(
        {.nick = "Me", .blob = lobby::encode_version_info({}), .flag = 1, .league = {}, .league_byte = 0});
    CHECK(session.sent() == std::vector<Bytes>{info});

    session.host(lobby::player_list(player_list()));
    session.host(lobby::team_message({.slot = 2, .team = team_data("Host team", 0)}));
    CHECK(session.client.step() == Step::JOINING);
    CHECK_FALSE(session.client.admitted());
    session.host(lobby::builtin_scheme(5));

    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.admitted());
    CHECK(session.client.end() == End::NONE);
    CHECK(session.sent().empty());
    CHECK(session.client.own_row() == OWN_ROW);
    CHECK(session.client.player_count() == 2);
    CHECK(lobby::row_text(session.client.rows()[0], lobby::row::NICK) == "Host");
    const auto teams = session.client.teams();
    REQUIRE(teams.size() == 1);
    CHECK(teams[0].slot == 2);
    CHECK(session.client.scheme_builtin() == 5);
    CHECK(session.client.scheme()[0] == 5);
    CHECK(session.client.scheme_valid());
    CHECK_FALSE(session.client.scheme_modified());
    CHECK(session.client.map_ready());
    CHECK_FALSE(session.client.download());
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.can_press_ready());
}

TEST_CASE("nothing happens before the connection is up", "[lobby][client]") {
    Session session;
    session.host(lobby::accepted(500));
    CHECK(session.client.step() == Step::CONNECTING);
    CHECK(session.sent().empty());
    CHECK_FALSE(session.client.press_ready());

    session.client.connected(0);
    session.client.connected(0);
    CHECK(session.sent().size() == 1);
}

TEST_CASE("the host asks for a password", "[lobby][client]") {
    Session with({.nick = "Me", .game_id = "42", .password = "secret", .flag = 1, .version = {}, .seed = SEED});
    with.client.connected(0);
    with.sent();
    with.host(lobby::bare(Opcode::PASSWORD_REQUIRED));
    CHECK(with.sent() == std::vector<Bytes>{lobby::password_answer("secret")});
    CHECK(with.client.version() == 1);
    with.host(lobby::accepted(500));
    CHECK(with.client.version() == 500);
    with.host(lobby::bare(Opcode::PASSWORD_REQUIRED));
    CHECK(with.client.end() == End::INVALID_DATA);
}

TEST_CASE("a password held goes at once, and the join then waits for the host with no countdown", "[lobby][client]") {
    Session session({.nick = "Me", .game_id = "42", .password = "secret", .flag = 1, .version = {}, .seed = SEED});
    session.client.connected(0);
    CHECK_FALSE(session.client.password_sent());
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 1000);
    CHECK_FALSE(session.client.password_asked());
    CHECK(session.client.password_sent());
    session.client.tick(1000000);
    CHECK(session.client.step() == Step::JOINING);
    session.host(lobby::accepted(500), 1000001);
    CHECK_FALSE(session.client.password_sent());
}

TEST_CASE("a password the host refuses ends the join, and counts as sent no more", "[lobby][client]") {
    Session session({.nick = "Me", .game_id = "42", .password = "wrong", .flag = 1, .version = {}, .seed = SEED});
    session.client.connected(0);
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 1000);
    REQUIRE(session.client.password_sent());
    session.host(lobby::bare(Opcode::WRONG_PASSWORD), 2000);
    CHECK(session.client.end() == End::WRONG_PASSWORD);
    CHECK_FALSE(session.client.password_sent());
}

TEST_CASE("without a password, the join asks the player, and sends the one given", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.sent();
    session.client.give_password("early");
    CHECK(session.sent().empty());

    CHECK_FALSE(session.client.password_deadline());
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 1000);
    CHECK(session.client.password_asked());
    CHECK(session.client.password_deadline() == 31000);
    CHECK(session.client.step() == Step::JOINING);
    CHECK(session.sent().empty());
    CHECK_FALSE(session.client.password_sent());

    // Its first 16 bytes, as the box takes them.
    session.client.give_password("a password far too long");
    CHECK(session.sent() == std::vector<Bytes>{lobby::password_answer("a password far t")});
    CHECK_FALSE(session.client.password_asked());
    CHECK(session.client.password_sent());
    CHECK(session.client.version() == 1);
    session.client.give_password("again");
    CHECK(session.sent().empty());

    // The host's next ask takes the one kept.
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 2000);
    CHECK(session.sent() == std::vector<Bytes>{lobby::password_answer("a password far t")});
    session.client.tick(1000000);
    CHECK(session.client.step() == Step::JOINING);
    session.host(lobby::accepted(500), 1000001);
    CHECK(session.client.version() == 500);
}

TEST_CASE("an empty password sends nothing, and stops the countdown while the join still asks", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.sent();
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 1000);
    session.client.give_password("");
    CHECK(session.sent().empty());
    CHECK(session.client.password_asked());
    CHECK_FALSE(session.client.password_sent());
    CHECK_FALSE(session.client.password_deadline());
    session.client.tick(1000000);
    CHECK(session.client.step() == Step::JOINING);

    // A NUL ends the box's text.
    session.client.give_password(std::string_view("\0hidden", 7));
    CHECK(session.sent().empty());
    session.client.give_password("secret");
    CHECK(session.sent() == std::vector<Bytes>{lobby::password_answer("secret")});
}

TEST_CASE("a password asked and not given within 30 s ends the join, with nothing sent", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.sent();
    session.host(lobby::bare(Opcode::PASSWORD_REQUIRED), 1000);
    // The 44 s for the host's answer count no more.
    session.client.tick(30999);
    CHECK(session.client.step() == Step::JOINING);
    session.client.tick(31000);
    CHECK(session.client.end() == End::PASSWORD_TIMED_OUT);
    CHECK(session.sent().empty());
    session.client.give_password("late");
    CHECK(session.sent().empty());
}

TEST_CASE("the host's refusals end the join", "[lobby][client]") {
    const std::vector<std::pair<Opcode, End>> refusals{
        {Opcode::WRONG_PASSWORD, End::WRONG_PASSWORD}, {Opcode::NICK_REFUSED, End::NICK_REFUSED},
        {Opcode::GAME_FULL, End::GAME_FULL},           {Opcode::WRONG_GAME_ID, End::WRONG_GAME_ID},
        {Opcode::WRONG_PROTOCOL, End::WRONG_PROTOCOL},
    };

    for (const auto& [opcode, end] : refusals) {
        Session session;
        session.client.connected(0);
        session.host(lobby::bare(opcode));
        CHECK(session.client.end() == end);
    }
}

TEST_CASE("a CD challenge is a host this client cannot answer", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    Bytes challenge(84);
    challenge[0] = static_cast<std::uint8_t>(Opcode::CHALLENGE);
    session.host(challenge);
    CHECK(session.client.end() == End::UNSUPPORTED_HOST);

    Session short_one;
    short_one.client.connected(0);
    short_one.host(lobby::bare(Opcode::CHALLENGE));
    CHECK(short_one.client.end() == End::INVALID_DATA);

    Session late;
    late.client.connected(0);
    late.host(lobby::accepted(500));
    late.host(challenge);
    CHECK(late.client.end() == End::INVALID_DATA);
}

TEST_CASE("the accept's version", "[lobby][client]") {
    Session old_host;
    old_host.client.connected(0);
    old_host.host(lobby::bare(Opcode::ACCEPTED));
    CHECK(old_host.client.version() == 1);
    CHECK(old_host.client.step() == Step::JOINING);

    Session too_old;
    too_old.client.connected(0);
    too_old.host(lobby::accepted(58));
    CHECK(too_old.client.end() == End::INVALID_DATA);

    Session twice;
    twice.client.connected(0);
    twice.host(lobby::accepted(500));
    twice.host(lobby::accepted(500));
    CHECK(twice.client.end() == End::INVALID_DATA);
}

TEST_CASE("a version under 59 takes the host's from its blob", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.host(lobby::bare(Opcode::ACCEPTED));
    session.host(lobby::player_list(player_list()));
    CHECK(session.client.version() == 500);

    Session no_host;
    no_host.client.connected(0);
    no_host.host(lobby::bare(Opcode::ACCEPTED));
    auto list = player_list();
    list.rows[0] = {};
    no_host.host(lobby::player_list(list));
    CHECK(no_host.client.version() == 1);
}

TEST_CASE("join messages out of order or broken are invalid data", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    auto list = player_list();
    list.players = 0;

    SECTION("a list before the accept") { session.host(lobby::player_list(player_list())); }
    SECTION("a list WA.exe refuses") {
        session.host(lobby::accepted(500));
        session.host(lobby::player_list(list));
    }

    SECTION("a team before the list") {
        session.host(lobby::accepted(500));
        session.host(lobby::team_message({.slot = 0, .team = team_data("T", 0)}));
    }

    SECTION("a scheme before the list") {
        session.host(lobby::accepted(500));
        session.host(lobby::scheme_message(-1, 0, Bytes(300)));
        CHECK_FALSE(session.client.scheme_valid());
    }

    SECTION("a short scheme") {
        session.host(lobby::accepted(500));
        session.host(lobby::player_list(player_list()));
        session.host(lobby::scheme_message(-1, 0, Bytes(200)));
    }

    SECTION("a built-in before the list") {
        session.host(lobby::accepted(500));
        session.host(lobby::builtin_scheme(5));
    }

    SECTION("a built-in WA.exe does not have") {
        session.host(lobby::accepted(500));
        session.host(lobby::player_list(player_list()));
        session.host(lobby::builtin_scheme(18));
        CHECK_FALSE(session.client.scheme_valid());
    }

    SECTION("a message of one byte") { session.host(hex("08")); }

    CHECK(session.client.end() == End::INVALID_DATA);
}

TEST_CASE("the teams a joining client refuses", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    std::int32_t version = 500;
    lobby::TeamMessage team{.slot = 0, .team = team_data("T", 0)};
    bool twice = false;

    SECTION("a slot already taken") { twice = true; }
    SECTION("a team of this player's own row") { team.team[lobby::team::OWNER] = OWN_ROW; }
    SECTION("a team of a row nobody is in") { team.team[lobby::team::OWNER] = 5; }
    SECTION("a host's team under version 476") {
        version = 475;
        team.team[lobby::team::OWNER] = static_cast<std::uint8_t>(-1);
    }

    SECTION("an owner past the host's") { team.team[lobby::team::OWNER] = static_cast<std::uint8_t>(-101); }
    SECTION("an owner past the table") { team.team[lobby::team::OWNER] = 13; }
    SECTION("a team WA.exe refuses") { team.slot = 6; }

    session.host(lobby::accepted(version));
    session.host(lobby::player_list(player_list()));
    session.host(lobby::team_message(team));

    if (twice) {
        CHECK(session.client.step() == Step::JOINING);
        session.host(lobby::team_message(team));
    }

    CHECK(session.client.end() == End::INVALID_DATA);
}

TEST_CASE("a host's team from version 476", "[lobby][client]") {
    Session session;
    session.join({.teams = {{.slot = 1, .team = team_data("T", -100)}}});
    CHECK(session.client.teams().size() == 1);
}

TEST_CASE("messages the join dialog does not know wait", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.host(lobby::chat("hello"));
    session.host(Bytes{});
    CHECK(session.client.step() == Step::JOINING);
}

TEST_CASE("a game with WORMHEAD rules greets the join with them", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.client.connected(0);
    session.sent();
    CHECK(session.client.wormhead_rules().empty());

    // The greeting is answered at once, and the join goes on.
    session.host(lobby::wormhead_greeting(hex("01 02 03")).value());
    CHECK(session.client.wormhead_rules() == hex("01 02 03"));
    CHECK(session.sent() == std::vector<Bytes>{lobby::bare(Opcode::WORMHEAD_ANSWER)});
    CHECK(session.client.step() == Step::JOINING);

    session.host(lobby::accepted(500));
    session.host(lobby::player_list(player_list()));
    session.host(lobby::builtin_scheme(5));
    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.wormhead_rules() == hex("01 02 03"));
}

TEST_CASE("a player who cannot play a game's WORMHEAD rules leaves without answering", "[lobby][client]") {
    const bool plays = GENERATE(false, true);
    Session session(
        {.nick = "Me",
         .game_id = "42",
         .password = std::nullopt,
         .flag = 1,
         .version = {},
         .seed = SEED,
         .plays_wormhead_rules = [plays](std::span<const std::uint8_t> rules) { return plays && rules.size() == 3; }});
    session.client.connected(0);
    session.sent();
    session.host(lobby::wormhead_greeting(hex("01 02 03")).value());

    if (plays) {
        CHECK(session.sent() == std::vector<Bytes>{lobby::bare(Opcode::WORMHEAD_ANSWER)});
        CHECK(session.client.step() == Step::JOINING);
    } else {
        CHECK(session.sent().empty());
        CHECK(session.client.end() == End::UNPLAYABLE_RULES);
        CHECK(session.client.wormhead_rules().empty());
    }
}

TEST_CASE("a greeting after the accept, with a bad header or no rules, is invalid data", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.client.connected(0);
    session.sent();

    SECTION("after the accept") {
        session.host(lobby::accepted(500));
        session.sent();
        session.host(lobby::wormhead_greeting(hex("01")).value());
    }

    SECTION("with a nonzero reserved word") { session.host(hex("48 57 FF FF 01")); }

    SECTION("with no rules") { session.host(hex("48 57 00 00")); }

    CHECK(session.client.end() == End::INVALID_DATA);
    CHECK(session.client.wormhead_rules().empty());
    CHECK(session.sent().empty());
}

TEST_CASE("a player who has no WORMHEAD rule support leaves without answering a greeting", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.sent();
    session.host(lobby::wormhead_greeting(hex("01")).value());

    CHECK(session.client.end() == End::UNPLAYABLE_RULES);
    CHECK(session.client.wormhead_rules().empty());
    CHECK(session.sent().empty());
}

TEST_CASE("a WORMHEAD greeting is refused after another greeting or a password prompt", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.client.connected(0);
    session.sent();
    Bytes original;

    SECTION("after another greeting") {
        original = hex("01");
        session.host(lobby::wormhead_greeting(original).value());
    }
    SECTION("while asking for the password") {
        session.host(lobby::bare(Opcode::PASSWORD_REQUIRED));
        REQUIRE(session.client.password_asked());
    }
    SECTION("after sending the password") {
        session.host(lobby::bare(Opcode::PASSWORD_REQUIRED));
        session.client.give_password("secret");
    }

    session.sent();
    session.host(lobby::wormhead_greeting(hex("01 02")).value());
    CHECK(session.client.end() == End::INVALID_DATA);
    CHECK(session.client.wormhead_rules() == original);
    CHECK(session.sent().empty());
}

TEST_CASE("a joined WORMHEAD lobby applies playable rules updates and clears ready flags", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t> rules) { return rules.size() <= 3; }});
    session.client.connected(0);
    session.host(lobby::wormhead_greeting(hex("01")).value());
    session.host(lobby::accepted(500));
    session.host(lobby::player_list(player_list()));
    session.host(lobby::team_message({.slot = 0, .team = team_data("Host team", 0)}));
    session.host(lobby::builtin_scheme(5));
    session.sent();
    REQUIRE(session.client.step() == Step::LOBBY);

    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    session.ready_up();
    REQUIRE(session.client.own_ready());
    REQUIRE(session.client.rows()[0][lobby::row::READY] != 0);

    // Simulate a READY press still in flight when WORMHEAD_RULES arrives.
    REQUIRE(session.client.press_ready());
    session.sent();

    session.host(lobby::wormhead_rules_update(hex("01 02 03")).value());
    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.wormhead_rules() == hex("01 02 03"));
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.rows()[0][lobby::row::READY] == 0);
    CHECK(session.client.can_press_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::bare(Opcode::WORMHEAD_RULES_ANSWER)});
}

TEST_CASE("a joined WORMHEAD lobby leaves when a rules update is unplayable or malformed", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t> rules) { return rules.size() == 1; }});
    session.client.connected(0);
    session.host(lobby::wormhead_greeting(hex("01")).value());
    session.host(lobby::accepted(500));
    session.host(lobby::player_list(player_list()));
    session.host(lobby::builtin_scheme(5));
    session.sent();
    REQUIRE(session.client.step() == Step::LOBBY);

    SECTION("unplayable rules") {
        session.host(lobby::wormhead_rules_update(hex("01 02")).value());
        CHECK(session.client.end() == End::UNPLAYABLE_RULES);
    }

    SECTION("malformed header") {
        session.host(hex("4A 57 FF FF 01"));
        CHECK(session.client.end() == End::INVALID_DATA);
    }

    SECTION("empty rules") {
        session.host(hex("4A 57 00 00"));
        CHECK(session.client.end() == End::INVALID_DATA);
    }

    CHECK(session.client.wormhead_rules() == hex("01"));
    CHECK(session.sent().empty());
}

TEST_CASE("a WA compatibility lobby ignores unexpected WORMHEAD rules updates", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.join();
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    session.ready_up();
    session.host(lobby::wormhead_rules_update(hex("01 02")).value());

    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.wormhead_rules().empty());
    CHECK(session.client.own_ready());
    CHECK(session.client.rows()[0][lobby::row::READY] != 0);
}

TEST_CASE("a joining client ignores an unexpected WORMHEAD rules update", "[lobby][client]") {
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.client.connected(0);
    session.sent();
    session.host(lobby::wormhead_rules_update(hex("01 02")).value());

    CHECK(session.client.step() == Step::JOINING);
    CHECK(session.client.wormhead_rules().empty());
    CHECK(session.sent().empty());
}

TEST_CASE("a joined WORMHEAD lobby ends on an oversized WORMHEAD_RULES frame before reading a following start",
          "[lobby][client]") {
    constexpr std::size_t OVERSIZED_BODY = lobby::MAX_MESSAGE_SIZE - wh::protocol::framing::HEADER_SIZE + 1;
    Bytes oversized_rules(OVERSIZED_BODY, 0x01);
    oversized_rules[0] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(Opcode::WORMHEAD_RULES) & 0xFFU);
    oversized_rules[1] = static_cast<std::uint8_t>(static_cast<std::uint16_t>(Opcode::WORMHEAD_RULES) >> 8U);
    oversized_rules[2] = 0;
    oversized_rules[3] = 0;

    Bytes oversized_map(OVERSIZED_BODY, 0x00);
    oversized_map[0] = static_cast<std::uint8_t>(Opcode::MAP_FILE);
    oversized_map[1] = 0;

    const lobby::JoinOptions wormhead_options{
        .nick = "Me",
        .game_id = "42",
        .password = std::nullopt,
        .flag = 1,
        .version = {},
        .seed = SEED,
        .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }};

    SECTION("joined WORMHEAD lobby drops oversized WORMHEAD_RULES and ignores trailing start") {
        Session session(wormhead_options);
        session.client.connected(0);
        session.host(lobby::wormhead_greeting(hex("01")).value());
        session.host(lobby::accepted(500));
        session.host(lobby::player_list(player_list()));
        session.host(lobby::builtin_scheme(5));
        session.sent();
        REQUIRE(session.client.step() == Step::LOBBY);

        session.client.received(framed(oversized_rules), 1);
        session.host(lobby::start_game({.seed = 9, .logic_version = 500}), 1);
        CHECK(session.client.end() == End::INVALID_DATA);
        CHECK(session.client.wormhead_rules() == hex("01"));
        CHECK_FALSE(session.client.start().has_value());
        CHECK(session.sent().empty());
    }

    SECTION("joined WORMHEAD lobby ignores oversized frames for other opcodes") {
        Session session(wormhead_options);
        session.client.connected(0);
        session.host(lobby::wormhead_greeting(hex("01")).value());
        session.host(lobby::accepted(500));
        session.host(lobby::player_list(player_list()));
        session.host(lobby::builtin_scheme(5));
        REQUIRE(session.client.step() == Step::LOBBY);

        session.client.received(framed(oversized_map), 1);
        CHECK(session.client.step() == Step::LOBBY);
        CHECK(session.client.wormhead_rules() == hex("01"));
    }

    SECTION("joined WA compatibility lobby ignores oversized WORMHEAD_RULES") {
        Session session;
        session.join();
        session.client.received(framed(oversized_rules), 1);
        CHECK(session.client.step() == Step::LOBBY);
        CHECK(session.client.wormhead_rules().empty());
    }

    SECTION("joining WORMHEAD client ignores oversized WORMHEAD_RULES") {
        Session session(wormhead_options);
        session.client.connected(0);
        session.client.received(framed(oversized_rules), 1);
        CHECK(session.client.step() == Step::JOINING);
        CHECK(session.client.wormhead_rules().empty());
    }
}

TEST_CASE("a connection that does not come up", "[lobby][client]") {
    Session session;
    session.client.connect_failed();
    CHECK(session.client.end() == End::TIMED_OUT);

    Session connected;
    connected.client.connected(0);
    connected.client.connect_failed();
    CHECK(connected.client.step() == Step::JOINING);
}

TEST_CASE("the join dialog's countdowns", "[lobby][client]") {
    Session waiting;
    waiting.client.tick(39999);
    CHECK(waiting.client.step() == Step::CONNECTING);
    waiting.client.tick(40000);
    CHECK(waiting.client.end() == End::TIMED_OUT);

    Session joining;
    joining.client.connected(100);
    joining.client.tick(44099);
    CHECK(joining.client.step() == Step::JOINING);
    joining.host(lobby::accepted(500), 10000);
    joining.client.tick(53999);
    CHECK(joining.client.step() == Step::JOINING);
    joining.client.tick(54000);
    CHECK(joining.client.end() == End::TIMED_OUT);

    Session joined;
    joined.join();
    joined.client.tick(1000000);
    CHECK(joined.client.step() == Step::LOBBY);
}

TEST_CASE("the join's scheme by its length", "[lobby][client]") {
    Session session;
    Join join;
    const Bytes bytes(402, 0x33);
    std::size_t first_default = 402;
    std::size_t first_zero = 402;
    std::size_t zeros_end = 402;

    SECTION("228 bytes: 216 of the scheme, then zeros") {
        join.scheme = lobby::scheme_message(-1, 1, std::span(bytes).first(219));
        first_zero = 216;
        zeros_end = 292;
        first_default = 402;
    }

    SECTION("304 bytes: the extended options' defaults") {
        join.scheme = lobby::scheme_message(-1, 1, std::span(bytes).first(295));
        first_default = 292;
    }

    SECTION("350 bytes: some of the extended options") {
        join.scheme = lobby::scheme_message(-1, 1, std::span(bytes).first(341));
        first_default = 292 + 49;
    }

    SECTION("411 bytes and more: all of them") { join.scheme = lobby::scheme_message(-1, 1, Bytes(420, 0x33)); }
    SECTION("under version 483 the extended options stay the defaults") {
        join.version = 482;
        join.scheme = lobby::scheme_message(-1, 1, bytes);
        first_default = 292;
    }

    SECTION("a host whose extended options stop at 101 bytes") {
        join.list = player_list(chained_blob(hex("02 00 06 04 04 03 F4 01 00 00")));
        join.scheme = lobby::scheme_message(-1, 1, Bytes(395, 0x33));
        first_default = 292 + 101;
    }

    SECTION("a host whose 4-byte tag 0 is far below 1026, or far above, is not such a host") {
        const auto tag0 = GENERATE(std::string("00 00 00 80"), std::string("FF FF FF 7F"));
        join.list = player_list(chained_blob(hex(std::format("04 00 {} 04 03 F4 01 00 00", tag0))));
        join.scheme = lobby::scheme_message(-1, 1, Bytes(420, 0x33));
    }

    SECTION("such a host's scheme under 404 bytes") {
        join.list = player_list(chained_blob(hex("02 00 06 04 04 03 F4 01 00 00")));
        join.scheme = lobby::scheme_message(-1, 1, Bytes(394, 0x33));
        first_default = 292;
    }

    session.join(join);
    REQUIRE(session.client.step() == Step::LOBBY);
    CHECK(session.client.admitted());
    CHECK(session.client.scheme_builtin() == -1);
    CHECK(session.client.scheme_modified());
    CHECK(session.client.scheme_valid());
    const auto& scheme = session.client.scheme();
    for (std::size_t at = 0; at < scheme.size(); ++at) {
        std::uint8_t expected = 0x33;

        if (at >= first_zero && at < zeros_end) {
            expected = 0;
        } else if (at >= first_default) {
            expected = FakeSchemes::DEFAULT_EXTENDED_BYTE;
        } else if (at >= zeros_end) {
            expected = 0;
        }

        CHECK(static_cast<int>(scheme[at]) == static_cast<int>(expected));
    }
}

TEST_CASE("a join's scheme that starts from a built-in, and one WA.exe refuses", "[lobby][client]") {
    Session session;
    session.schemes.valid = false;
    session.join({.scheme = lobby::scheme_message(7, 0, Bytes(219, 0x44))});

    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.scheme_builtin() == 7);
    CHECK(session.client.scheme()[0] == 0x44);
    CHECK(session.client.scheme()[300] == 7);
    CHECK_FALSE(session.client.scheme_valid());
}

TEST_CASE("a scheme from a built-in the client lacks keeps the scheme it had", "[lobby][client]") {
    Session session;
    session.join({.scheme = lobby::scheme_message(0, 0, Bytes(219, 0x44))});
    CHECK(session.client.scheme_builtin() == -1);
    CHECK(session.client.scheme()[300] == 0);
}

TEST_CASE("the lobby's scheme by its length and the host's version", "[lobby][client]") {
    Session session;
    Join join;
    Bytes scheme;
    bool valid = true;
    std::size_t copied = 0;
    std::size_t zeros_end = 0;
    bool defaults = false;

    SECTION("228 bytes") {
        scheme = lobby::scheme_message(-1, 1, Bytes(219, 0x33));
        copied = 216;
        zeros_end = 292;
    }

    SECTION("250 bytes, refused from version 483") {
        scheme = lobby::scheme_message(-1, 1, Bytes(241, 0x33));
        valid = false;
    }

    SECTION("250 bytes under version 483") {
        join.version = 482;
        scheme = lobby::scheme_message(-1, 1, Bytes(241, 0x33));
        copied = 216;
        zeros_end = 292;
    }

    SECTION("304 bytes") {
        scheme = lobby::scheme_message(-1, 1, Bytes(295, 0x33));
        copied = 292;
        defaults = true;
    }

    SECTION("411 bytes under version 483") {
        join.version = 482;
        scheme = lobby::scheme_message(-1, 1, Bytes(402, 0x33));
        copied = 292;
        defaults = true;
    }

    SECTION("411 bytes and more") {
        scheme = lobby::scheme_message(-1, 1, Bytes(410, 0x33));
        copied = 402;
    }

    SECTION("350 bytes") {
        scheme = lobby::scheme_message(-1, 1, Bytes(341, 0x33));
        copied = 341;
        defaults = true;
    }

    SECTION("404 bytes from a host whose extended options stop at 101") {
        join.list = player_list(chained_blob(hex("02 00 06 04 04 03 F4 01 00 00")));
        scheme = lobby::scheme_message(-1, 1, Bytes(395, 0x33));
        copied = 393;
        defaults = true;
    }

    SECTION("any other length from such a host") {
        join.list = player_list(chained_blob(hex("02 00 06 04 04 03 F4 01 00 00")));
        scheme = lobby::scheme_message(-1, 1, Bytes(396, 0x33));
        valid = false;
    }

    SECTION("under 228 bytes") {
        scheme = lobby::scheme_message(-1, 1, Bytes(200, 0x33));
        valid = false;
    }

    session.join(join);
    session.host(scheme);

    CHECK(session.client.scheme_valid() == valid);
    CHECK(session.client.scheme_modified() == valid);

    if (valid) {
        const auto& body = session.client.scheme();
        for (std::size_t at = 0; at < body.size(); ++at) {
            std::uint8_t expected = 5;

            if (at < copied) {
                expected = 0x33;
            } else if (at < zeros_end) {
                expected = 0;
            } else if (defaults && at >= lobby::SCHEME_EXTENDED_OFFSET) {
                expected = FakeSchemes::DEFAULT_EXTENDED_BYTE;
            }

            CHECK(static_cast<int>(body[at]) == static_cast<int>(expected));
        }
    }
}

TEST_CASE("a lobby scheme WA.exe's extended check refuses", "[lobby][client]") {
    Session session;
    session.join();
    session.schemes.valid = false;
    session.host(lobby::scheme_message(3, 1, Bytes(295, 0x33)));

    CHECK_FALSE(session.client.scheme_valid());
    CHECK_FALSE(session.client.scheme_modified());
    CHECK(session.client.scheme_builtin() == 3);
}

TEST_CASE("a built-in scheme in the lobby", "[lobby][client]") {
    Session session;
    session.join();
    session.host(lobby::builtin_scheme(9));
    CHECK(session.client.scheme()[0] == 9);
    CHECK(session.client.scheme_valid());
    session.host(lobby::builtin_scheme(0));
    CHECK_FALSE(session.client.scheme_valid());
    CHECK(session.client.step() == Step::LOBBY);
}

TEST_CASE("a player list in the lobby is taken only into an empty lobby", "[lobby][client]") {
    Session empty;
    auto list = player_list();
    list.rows = {};
    empty.join({.list = list, .teams = {}});
    CHECK(empty.client.player_count() == 0);
    auto broken = player_list();
    broken.players = 0;
    empty.host(lobby::player_list(broken));
    CHECK(empty.client.player_count() == 0);
    empty.host(lobby::player_list(player_list()));
    CHECK(empty.client.player_count() == 2);
    auto three = player_list();
    three.rows[2] = player_row("Other", {});
    empty.host(lobby::player_list(three));
    CHECK(empty.client.player_count() == 2);
}

TEST_CASE("players joining the lobby", "[lobby][client]") {
    Session session;
    session.join();
    const lobby::PlayerJoined guest{.nick = "Guest",
                                    .blob = lobby::encode_version_info({}),
                                    .flag = 9,
                                    .machine = -1,
                                    .league = "league",
                                    .league_byte = 2};
    session.host(lobby::player_joined(guest));

    REQUIRE(session.client.player_count() == 3);
    const auto& added = session.client.rows()[2];
    CHECK(lobby::row_text(added, lobby::row::NICK) == "Guest");
    CHECK(lobby::row_text(added, lobby::row::LEAGUE) == "league");
    CHECK(added[lobby::row::FLAG] == 9);
    CHECK(added[lobby::row::MACHINE] == 0xFF);
    CHECK(added[lobby::row::MACHINE + 1] == 0xFF);
    CHECK(added[lobby::row::LOADED] == 1);
    CHECK(added[lobby::row::READY] == 0);
    CHECK(added[lobby::row::LEAGUE_BYTE] == 2);
    CHECK(added[lobby::row::BLOB] == 0x5E);

    auto refused = guest;
    SECTION("the same nick again") {}
    SECTION("flag 0") {
        refused.nick = "Other";
        refused.flag = 0;
    }

    SECTION("flag 51") {
        refused.nick = "Other";
        refused.flag = 51;
    }

    SECTION("a nick WA.exe does not allow") { refused.nick = "A B"; }
    SECTION("a message cut short") {
        const Bytes whole = lobby::player_joined(refused);
        session.host(Bytes(whole.begin(), whole.begin() + 100));
        refused.nick = "Other";
        refused.flag = 0;
    }

    session.host(lobby::player_joined(refused));
    CHECK(session.client.player_count() == 3);
}

TEST_CASE("a player joining takes every ready flag back, added or not", "[lobby][client]") {
    Session session;
    session.join();
    session.ready_up();
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    REQUIRE(session.client.own_ready());
    REQUIRE(session.client.rows()[0][lobby::row::READY] == 1);

    Bytes joined =
        lobby::player_joined({.nick = "Guest", .blob = {}, .flag = 1, .machine = 1, .league = {}, .league_byte = 0});

    if (GENERATE(false, true)) {
        joined.resize(100);
    }

    session.host(joined);
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.rows()[0][lobby::row::READY] == 0);
    CHECK(session.sent().empty());
}

TEST_CASE("a player joining a lobby whose first seven rows are taken", "[lobby][client]") {
    Session session;
    auto list = player_list();

    for (std::size_t at = 2; at < 7; ++at) {
        list.rows[at] = player_row(std::format("P{}", at), {});
    }

    session.join({.list = list});
    session.host(
        lobby::player_joined({.nick = "Late", .blob = {}, .flag = 1, .machine = 0, .league = {}, .league_byte = 0}));
    CHECK(session.client.player_count() == 7);
}

TEST_CASE("an old host's nick may use any character", "[lobby][client]") {
    Session session;
    session.join({.version = 120});
    session.host(
        lobby::player_joined({.nick = "A B", .blob = {}, .flag = 1, .machine = 0, .league = {}, .league_byte = 0}));
    CHECK(session.client.player_count() == 3);
}

TEST_CASE("a player leaving takes their teams", "[lobby][client]") {
    Session session;
    auto list = player_list();
    list.rows[2] = player_row("Guest", {});
    session.join(
        {.list = list,
         .teams = {{.slot = 0, .team = team_data("Host team", 0)}, {.slot = 3, .team = team_data("Guest team", 2)}}});
    REQUIRE(session.client.teams().size() == 2);

    session.host(lobby::player_left(2));
    CHECK(session.client.player_count() == 2);
    CHECK(session.client.teams().size() == 1);
    CHECK(session.sent().empty());
    session.host(lobby::player_left(0));
    session.host(hex("19 00 00 00 02"));
    CHECK(session.client.player_count() == 2);
}

TEST_CASE("under a host older than 92 a player leaving takes back the ready flag", "[lobby][client]") {
    Session session;
    session.join({.list = player_list(host_blob(91))});
    session.ready_up();
    REQUIRE(session.client.own_ready());

    session.host(lobby::player_left(5));
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = OWN_ROW})});
    session.host(lobby::player_left(5));
    CHECK(session.sent().empty());
}

TEST_CASE("a team taken out by name", "[lobby][client]") {
    Session session;
    session.join({.teams = {{.slot = 0, .team = team_data("One", 0)}, {.slot = 1, .team = team_data("Two", 0)}}});
    session.host(lobby::team_removed("Three"));
    session.host(hex("10 00 00 00"));
    CHECK(session.client.teams().size() == 2);
    session.host(lobby::team_removed("Two"));
    REQUIRE(session.client.teams().size() == 1);
    CHECK(session.client.teams()[0].slot == 0);
}

TEST_CASE("the scheme options the host changes", "[lobby][client]") {
    Session session;
    session.join();
    const std::vector<std::pair<Opcode, std::size_t>> options{
        {Opcode::ROUND_TIME, std::size_t{0x17}},     {Opcode::TURN_TIME, std::size_t{0x16}},
        {Opcode::NUMBER_OF_WINS, std::size_t{0x18}}, {Opcode::WORM_SELECT, std::size_t{0x09}},
        {Opcode::WORM_ENERGY, std::size_t{0x15}},    {Opcode::WORM_PLACEMENT, std::size_t{0x14}},
    };
    std::uint8_t value = 40;

    for (const auto& [opcode, offset] : options) {
        session.host(lobby::option(opcode, value));
        CHECK(session.client.scheme()[offset] == value);
        ++value;
    }

    CHECK(session.client.scheme_modified());
    session.host(hex("11 00 00 00"));
    CHECK(session.client.scheme()[0x17] == 40);
}

TEST_CASE("team colours step and wrap", "[lobby][client]") {
    Session session;
    session.join({.teams = {{.slot = 0, .team = team_data("A", 0, 5)},
                            {.slot = 1, .team = team_data("B", 0, 1)},
                            {.slot = 2, .team = team_data("C", -1, 2)}}});
    const auto colour = [&session](std::size_t slot) {
        const auto teams = session.client.teams();
        return teams[slot].data[lobby::team::COLOUR];
    };

    session.host(lobby::team_step(Opcode::TEAM_COLOUR, {.slot = 0, .step = 1}));
    CHECK(colour(0) == 0);
    session.host(lobby::team_step(Opcode::TEAM_COLOUR, {.slot = 0, .step = -1}));
    CHECK(colour(0) == 5);
    CHECK(colour(1) == 1);

    session.host(lobby::team_step(Opcode::TEAM_COLOUR_GROUP, {.slot = 1, .step = 1}));
    CHECK(colour(0) == 2);
    CHECK(colour(1) == 2);
    CHECK(colour(2) == 2);
    session.host(lobby::team_step(Opcode::TEAM_COLOUR_GROUP, {.slot = 2, .step = 2}));
    CHECK(colour(0) == 2);
    CHECK(colour(2) == 4);

    session.host(hex("16 00 00 00 00 00 00 00"));
    CHECK(colour(0) == 2);
}

TEST_CASE("handicaps step and wrap", "[lobby][client]") {
    Session session;
    session.join();
    const auto handicap = [&session] {
        return static_cast<std::int8_t>(session.client.teams()[0].data[lobby::team::HANDICAP]);
    };

    session.host(lobby::team_step(Opcode::TEAM_HANDICAP, {.slot = 0, .step = 1}));
    CHECK(handicap() == 1);
    session.host(lobby::team_step(Opcode::TEAM_HANDICAP, {.slot = 0, .step = 1}));
    CHECK(handicap() == -1);
    session.host(lobby::team_step(Opcode::TEAM_HANDICAP, {.slot = 0, .step = -1}));
    CHECK(handicap() == 1);
    session.host(hex("17 00 00 00 00 00 00 00"));
    CHECK(handicap() == 1);
}

TEST_CASE("worm counts stay 1 to 8 and within the game's total", "[lobby][client]") {
    Session session;
    session.join();
    const auto worms = [&session] { return session.client.teams()[0].data[lobby::team::WORMS]; };

    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = 4}));
    CHECK(worms() == 8);
    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = 1}));
    CHECK(worms() == 8);
    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = -8}));
    CHECK(worms() == 8);
    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = -7}));
    CHECK(worms() == 1);
    session.host(hex("18 00 00 00 00 00 00 00"));
    CHECK(worms() == 1);
}

TEST_CASE("an old lobby's 18 worms", "[lobby][client]") {
    Session session;
    auto list = player_list();
    list.rows[0] = {};
    list.rows[2] = player_row("Guest", {});
    session.client.connected(0);
    session.host(lobby::bare(Opcode::ACCEPTED));
    session.host(lobby::player_list(list));

    for (std::int32_t slot = 0; slot < 3; ++slot) {
        auto team = team_data(std::format("T{}", slot), 2);
        team[lobby::team::WORMS] = 6;
        session.host(lobby::team_message({.slot = slot, .team = team}));
    }

    session.host(lobby::builtin_scheme(1));
    REQUIRE(session.client.version() == 1);
    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = 1}));
    CHECK(session.client.teams()[0].data[lobby::team::WORMS] == 6);
    session.host(lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = -1}));
    CHECK(session.client.teams()[0].data[lobby::team::WORMS] == 5);
}

TEST_CASE("teams the host adds", "[lobby][client]") {
    Session session;
    auto list = player_list();
    list.rows[2] = player_row("Guest", {});
    session.join({.list = list});

    session.host(lobby::team_added(0, team_data("Host two", 0)));
    auto teams = session.client.teams();
    REQUIRE(teams.size() == 2);
    CHECK(teams[1].slot == 1);
    CHECK(teams[1].data[lobby::team::COLOUR] == 3);
    CHECK(teams[1].data[lobby::team::WORMS] == 3);
    CHECK(teams[1].data[lobby::team::ACTIVE] == 1);

    session.host(lobby::team_added(2, team_data("Guest one", 2)));
    teams = session.client.teams();
    REQUIRE(teams.size() == 3);
    CHECK(teams[2].data[lobby::team::COLOUR] == 0);

    const auto count = session.client.teams().size();
    SECTION("a team of this player's own row") { session.host(lobby::team_added(OWN_ROW, team_data("Mine", OWN_ROW))); }
    SECTION("a team of a row nobody is in") { session.host(lobby::team_added(7, team_data("Nobody", 7))); }
    SECTION("a name already in the game") { session.host(lobby::team_added(2, team_data("Guest one", 2))); }
    SECTION("a message cut short") {
        Bytes cut(100);
        cut[0] = static_cast<std::uint8_t>(Opcode::TEAM_ADDED);
        session.host(cut);
    }

    CHECK(session.client.teams().size() == count);
}

TEST_CASE("a team added when every slot is taken", "[lobby][client]") {
    Session session;
    Join join;
    join.teams.clear();

    for (std::int32_t slot = 0; slot < 6; ++slot) {
        join.teams.push_back({.slot = slot, .team = team_data(std::format("T{}", slot), 0)});
    }

    session.join(join);
    session.host(lobby::team_added(0, team_data("Seventh", 0)));
    CHECK(session.client.teams().size() == 6);
}

TEST_CASE("the ready button", "[lobby][client]") {
    Session session;
    session.join();

    REQUIRE(session.client.press_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    CHECK_FALSE(session.client.own_ready());
    CHECK_FALSE(session.client.can_press_ready());
    CHECK_FALSE(session.client.press_ready());

    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.client.rows()[0][lobby::row::READY] == 1);
    CHECK_FALSE(session.client.can_press_ready());

    session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
    CHECK(session.client.own_ready());
    CHECK(session.client.can_press_ready());
    REQUIRE(session.client.press_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = OWN_ROW})});

    session.host(lobby::ready_flag({.ready = 1, .row = 13}));
    session.host(lobby::ready_flag({.ready = 1, .row = -1}));
    session.host(hex("0F 00 00 00 01 00 00 00"));
    CHECK(session.client.own_ready());
}

TEST_CASE("no ready without a team in the game", "[lobby][client]") {
    Session session;
    session.join({.teams = {}});
    CHECK_FALSE(session.client.can_press_ready());
    CHECK_FALSE(session.client.press_ready());
    CHECK(session.sent().empty());
}

TEST_CASE("the host starts", "[lobby][client]") {
    Session session;
    session.join();

    SECTION("this player is ready: the match starts") {
        session.ready_up();
        session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
        CHECK(session.client.end() == End::STARTED);
        CHECK(session.client.start() == lobby::StartGame{.seed = 9, .logic_version = 500});
    }

    SECTION("what came after the start is the round's session's") {
        namespace framing = wh::protocol::framing;
        session.ready_up();
        Bytes bytes = framed(lobby::start_game({.seed = 9, .logic_version = 500}));
        const Bytes game = framing::frame(framing::Channel::GAME, hex("01 02 03"));
        bytes.insert(bytes.end(), game.begin(), game.end());
        session.client.received(bytes, 1);
        REQUIRE(session.client.end() == End::STARTED);

        framing::Receiver stream = session.client.hand_over();
        session.client.received(game, 2);
        stream.set_channel(framing::Channel::GAME);
        CHECK(stream.receive(64).value() == hex("01 02 03"));
        CHECK_FALSE(stream.receive(64).has_value());
    }

    SECTION("this player is not: the button starts it") {
        session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
        CHECK(session.client.step() == Step::LOBBY);
        CHECK(session.client.start_pending());
        REQUIRE(session.client.can_press_ready());
        REQUIRE(session.client.press_ready());
        CHECK(session.client.end() == End::STARTED);
        CHECK(session.client.own_ready());
        CHECK_FALSE(session.client.start_pending());
        CHECK(session.sent().empty());
    }

    SECTION("a start with no version runs at the lobby's") {
        session.ready_up();
        Bytes start = lobby::start_game({.seed = 9, .logic_version = 500});
        start[8] = 0;
        session.host(start);
        CHECK(session.client.start().value().logic_version == 500);
        CHECK(session.client.end() == End::STARTED);
    }

    SECTION("a version WA.exe refuses") {
        session.host(lobby::start_game({.seed = 9, .logic_version = 600}));
        CHECK(session.client.end() == End::START_REFUSED);
    }

    SECTION("a scheme WA.exe refused") {
        session.host(lobby::builtin_scheme(0));
        session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
        CHECK(session.client.end() == End::START_REFUSED);
    }

    SECTION("a map still coming") {
        session.host(lobby::map_chunk(10, 0, Bytes(5)));
        session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
        CHECK(session.client.end() == End::START_REFUSED);
    }
}

TEST_CASE("a start raises the lobby's version", "[lobby][client]") {
    Session session;
    session.join({.version = 400});
    session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
    CHECK(session.client.version() == 500);
    session.host(lobby::start_game({.seed = 9, .logic_version = 450}));
    CHECK(session.client.version() == 500);
}

TEST_CASE("generated maps and map files", "[lobby][client]") {
    Session session;
    session.join();
    lobby::MapBytes descriptor{};
    std::ranges::fill_n(descriptor.begin(), 33, std::uint8_t{'m'});
    session.host(lobby::map_descriptor(descriptor));
    CHECK_FALSE(session.client.map_ready());
    CHECK_FALSE(session.client.can_press_ready());
    CHECK_FALSE(session.client.press_ready());

    descriptor[32] = 0;
    session.host(lobby::map_descriptor(descriptor));
    CHECK(session.client.map_ready());

    session.host(hex("21 00 00 00 05 00 00 00"));
    CHECK_FALSE(session.client.map_ready());
    session.host(lobby::map_file(Bytes(5)));
    CHECK(session.client.map_ready());
}

TEST_CASE("a map file in pieces", "[lobby][client]") {
    Session session;
    session.join();
    session.ready_up();
    REQUIRE(session.client.own_ready());

    session.host(lobby::map_chunk(10, 0, Bytes(4)));
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.sent().empty());
    REQUIRE(session.client.download());
    CHECK(session.client.download().value().total == 10);
    CHECK(session.client.download().value().received == 4);

    session.host(lobby::map_chunk(10, 4, Bytes(6)));
    CHECK_FALSE(session.client.download());
    CHECK(session.client.map_ready());

    session.host(lobby::map_chunk(10, 9, Bytes(6)));
    CHECK_FALSE(session.client.map_ready());
}

TEST_CASE("a ready the host drops while it sends the map takes another press in a WORMHEAD lobby alone",
          "[lobby][client]") {
    const bool wormhead = GENERATE(true, false);
    CAPTURE(wormhead);
    Session session({.nick = "Me",
                     .game_id = "42",
                     .password = std::nullopt,
                     .flag = 1,
                     .version = {},
                     .seed = SEED,
                     .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }});
    session.client.connected(0);
    if (wormhead) {
        session.host(lobby::wormhead_greeting(hex("01")).value());
    }

    session.host(lobby::accepted(500));
    session.host(lobby::player_list(player_list()));
    session.host(lobby::team_message({.slot = 0, .team = team_data("Host team", 0)}));
    session.host(lobby::builtin_scheme(5));
    REQUIRE(session.client.step() == Step::LOBBY);

    // The first piece crosses the ready on its way, which the host drops.
    REQUIRE(session.client.press_ready());
    session.sent();
    session.host(lobby::map_chunk(10, 0, Bytes(4)));
    CHECK_FALSE(session.client.can_press_ready());

    session.host(lobby::map_chunk(10, 4, Bytes(6)));
    REQUIRE(session.client.map_ready());
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.can_press_ready() == wormhead);
    CHECK(session.client.press_ready() == wormhead);
    const std::vector<Bytes> pressed{lobby::ready_flag({.ready = 1, .row = OWN_ROW})};
    CHECK(session.sent() == (wormhead ? pressed : std::vector<Bytes>{}));
}

TEST_CASE("the host's map: a named map, a file, a file in pieces", "[lobby][client]") {
    Session session;
    session.join();
    CHECK(session.client.map() == lobby::HostMap{});

    lobby::MapBytes descriptor{};
    put_text(descriptor, 0, "Horny");
    descriptor[33] = 1;
    session.host(lobby::map_descriptor(descriptor));
    CHECK(session.client.map() == lobby::HostMap{.name = "Horny", .flag = true, .file = {}});

    SECTION("a map it refuses leaves the last") {
        lobby::MapBytes unended{};
        std::ranges::fill_n(unended.begin(), 33, std::uint8_t{'m'});
        session.host(lobby::map_descriptor(unended));
        CHECK_FALSE(session.client.map_ready());
        CHECK(session.client.map().name == "Horny");
        session.host(hex("21 00 00 00 05 00 00 00"));
        CHECK(session.client.map().name == "Horny");
    }

    SECTION("a whole file takes the name's place") {
        session.host(lobby::map_file(Bytes{1, 2, 3, 4, 5}));
        CHECK(session.client.map().name.empty());
        CHECK(session.client.map().file == Bytes{1, 2, 3, 4, 5});
    }

    SECTION("a file in pieces, once it is whole") {
        session.host(lobby::map_chunk(6, 0, Bytes{9, 9}));
        session.host(lobby::map_chunk(6, 0, Bytes{1, 2, 3}));
        CHECK(session.client.map().name == "Horny");
        CHECK(session.client.map().file.empty());
        session.host(lobby::map_chunk(6, 3, Bytes{4, 5, 6}));
        CHECK(session.client.map().name.empty());
        CHECK(session.client.map().file == Bytes{1, 2, 3, 4, 5, 6});

        session.host(lobby::map_chunk(2, 0, Bytes{7, 7}));
        CHECK(session.client.map().file == Bytes{7, 7});
    }

    SECTION("pieces out of order, each at its offset") {
        session.host(lobby::map_chunk(6, 0, Bytes{1}));
        session.host(lobby::map_chunk(6, 4, Bytes{5, 6}));
        CHECK(session.client.map_ready());
        CHECK(session.client.map().file == Bytes{1, 0, 0, 0, 5, 6});

        session.host(lobby::map_chunk(6, 0, Bytes{1}));
        session.host(lobby::map_chunk(6, 4, Bytes{5}));
        session.host(lobby::map_chunk(6, 1, Bytes{2, 3, 4}));
        CHECK(session.client.download().value().received == 4);
        session.host(lobby::map_chunk(6, 5, Bytes{6}));
        CHECK(session.client.map().file == Bytes{1, 2, 3, 4, 5, 6});
    }

    SECTION("a file past the library's limit is noted, not kept") {
        constexpr auto LIMIT = static_cast<std::int32_t>(lobby::MAX_MAP_FILE);
        const std::int32_t total = std::numeric_limits<std::int32_t>::max();
        session.host(lobby::map_chunk(total, 0, Bytes{1}));
        // A piece at the end of a 2 GB file, as WA.exe writes it.
        session.host(lobby::map_chunk(total, LIMIT, Bytes{2}));
        CHECK(session.client.download().value().received == LIMIT + 1);
        session.host(lobby::map_chunk(total, 1, Bytes{3}));
        CHECK(session.client.download().value().received == 2);
        session.host(lobby::map_chunk(total, total - 1, Bytes{4}));
        CHECK(session.client.map_ready());
        CHECK(session.client.map().oversized);
        CHECK(session.client.map().file.empty());

        // One that ends at the limit is kept, and a new one starts over.
        session.host(lobby::map_chunk(LIMIT, 0, Bytes{5}));
        session.host(lobby::map_chunk(LIMIT, LIMIT - 1, Bytes{6}));
        CHECK_FALSE(session.client.map().oversized);
        CHECK(session.client.map().file.size() == lobby::MAX_MAP_FILE);
        CHECK(session.client.map().file.front() == 5);
        CHECK(session.client.map().file.back() == 6);

        // A whole file clears the mark.
        session.host(lobby::map_chunk(total, LIMIT, Bytes{7}));
        session.host(lobby::map_chunk(total, total - 1, Bytes{8}));
        REQUIRE(session.client.map().oversized);
        session.host(lobby::map_file(Bytes{9}));
        CHECK_FALSE(session.client.map().oversized);
        CHECK(session.client.map().file == Bytes{9});
    }
}

TEST_CASE("under logic version -1 a map file's theme word moves down", "[lobby][client]") {
    const auto file = [](std::uint32_t type, std::uint32_t word, std::size_t size = 40) {
        Bytes bytes(size);

        for (std::size_t byte = 0; byte < 4; ++byte) {
            bytes[byte] = static_cast<std::uint8_t>(type >> (8 * byte));

            if (size >= 40) {
                bytes[36 + byte] = static_cast<std::uint8_t>(word >> (8 * byte));
            }
        }

        return bytes;
    };
    const auto version = GENERATE(-4, -2, -1);
    // A host that names no version in its answer runs at the one its blob
    // says.
    Session session;
    session.client.connected(0);
    session.host(hex("08 00 00 00"));
    session.host(lobby::player_list(player_list(host_blob(static_cast<std::uint16_t>(version)))));
    session.host(lobby::team_message({.slot = 0, .team = team_data("Host team", 0)}));
    session.host(lobby::builtin_scheme(5));
    REQUIRE(session.client.step() == Step::LOBBY);
    REQUIRE(session.client.version() == version);

    session.host(lobby::map_file(file(1, 26)));
    const std::uint32_t moved = version == -4 ? 26u - 0x20000u : version == -2 ? 26u - 0x10000u : 26u;
    CHECK(session.client.map().file == file(1, moved));
    session.host(lobby::map_file(file(2, 5)));
    CHECK(session.client.map().file == file(2, version < -1 ? 5u - 0x10000u : 5u));
    session.host(lobby::map_file(file(3, 5)));
    CHECK(session.client.map().file == file(3, 5));
    session.host(lobby::map_file(file(1, 5, 39)));
    CHECK(session.client.map().file == file(1, 5, 39));
}

TEST_CASE("under a host older than 121 a map transfer takes back the ready flag", "[lobby][client]") {
    Session session;
    session.join({.list = player_list(host_blob(120))});
    session.ready_up();

    session.host(lobby::map_chunk(10, 0, Bytes(10)));
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = OWN_ROW})});
    CHECK(session.client.map_ready());
}

TEST_CASE("a new map takes back every ready flag and tells no one", "[lobby][client]") {
    Session session;
    session.join();
    session.ready_up();
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    REQUIRE(session.client.own_ready());
    REQUIRE(session.client.rows()[0][lobby::row::READY] == 1);

    SECTION("a named map") {
        lobby::MapBytes descriptor{};
        put_text(descriptor, 0, "Horny");
        session.host(lobby::map_descriptor(descriptor));
    }
    SECTION("a map file") { session.host(lobby::map_file(Bytes(5))); }
    SECTION("the first piece of a file") {
        session.host(lobby::map_chunk(10, 0, Bytes(4)));
        CHECK(session.client.download());
    }

    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.rows()[0][lobby::row::READY] == 0);
    CHECK(session.sent().empty());
}

TEST_CASE("chat lines", "[lobby][client]") {
    Session session;
    session.join();

    for (int line = 0; line < 101; ++line) {
        session.host(lobby::chat(std::format("GRP:Host:All:line {}", line)));
    }

    session.host(hex("00 00"));
    REQUIRE(session.client.chat().size() == 100);
    CHECK(session.client.chat().front().text == "line 1");
    CHECK(session.client.chat().back().from == "Host");
}

TEST_CASE("the player's own line goes to the host and shows with the host's", "[lobby][client]") {
    Session session;
    session.client.say("GLB:Me:ALL:too early");
    CHECK(session.sent().empty());

    session.join();
    session.host(lobby::chat("GLB:Host:ALL:hi"));
    session.client.say("PRV:Me:Host:hello");
    CHECK(session.sent() == std::vector<Bytes>{lobby::chat("PRV:Me:Host:hello")});
    REQUIRE(session.client.chat().size() == 2);
    const lobby::ChatLine& said = session.client.chat().back();
    CHECK(said.type == "PRV");
    CHECK(said.from == "Me");
    CHECK(said.to == "Host");
    CHECK(said.text == "hello");

    session.host(lobby::bare(Opcode::GAME_CLOSED));
    session.client.say("GLB:Me:ALL:too late");
    CHECK(session.sent().empty());
    CHECK(session.client.chat().size() == 2);
}

TEST_CASE("away, the player turns ready whenever the host does, and says so only when it wasn't", "[lobby][client]") {
    Session session;
    session.client.go_away();
    CHECK_FALSE(session.client.away());

    session.join();
    session.client.go_away();
    CHECK(session.client.away());
    CHECK(session.sent().empty());
    CHECK_FALSE(session.client.own_ready());

    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    CHECK(session.client.own_ready());

    // The host's ready again, or /afk again, while the player is ready sends
    // nothing (WA.exe sends only a change).
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    session.client.go_away();
    CHECK(session.sent().empty());
    CHECK(session.client.own_ready());

    // Once the host took the player's ready back, its next ready readies
    // the player again. Any value but 0 is the host's ready, even one whose
    // byte in the row is 0.
    for (const std::int32_t ready : {1, 2, 256}) {
        CAPTURE(ready);
        session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
        REQUIRE_FALSE(session.client.own_ready());
        session.host(lobby::ready_flag({.ready = ready, .row = 0}));
        CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
        CHECK(session.client.own_ready());
    }

    // Another player's ready, or the host's going off, does nothing, though
    // the player isn't ready.
    session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
    session.host(lobby::ready_flag({.ready = 1, .row = 2}));
    session.host(lobby::ready_flag({.ready = 0, .row = 0}));
    CHECK(session.sent().empty());
    CHECK_FALSE(session.client.own_ready());
    session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));

    // Typing ends it, and the ready stays.
    session.client.come_back();
    CHECK_FALSE(session.client.away());
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent().empty());
    CHECK(session.client.own_ready());
}

TEST_CASE("away with the host ready, the player is ready at once, once the map is in", "[lobby][client]") {
    Session session;
    session.join();
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent().empty());

    session.client.go_away();
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    CHECK(session.client.own_ready());

    // A map refused: no ready until one sent in pieces is in, at its last
    // piece.
    session.host(hex("21 00 00 00 05 00 00 00"));
    REQUIRE_FALSE(session.client.map_ready());
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent().empty());
    // The first piece takes the host's ready too; the host's next one
    // waits for the last piece.
    session.host(lobby::map_chunk(10, 0, Bytes(4)));
    CHECK_FALSE(session.client.own_ready());
    CHECK(session.client.rows()[0][lobby::row::READY] == 0);
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent().empty());
    // /afk again with the host ready but the map still coming waits too.
    session.client.go_away();
    CHECK(session.sent().empty());
    session.host(lobby::map_chunk(10, 4, Bytes(6)));
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    CHECK(session.client.own_ready());

    // Not away, a map's last piece readies nobody.
    session.client.come_back();
    session.host(lobby::map_chunk(10, 0, Bytes(10)));
    CHECK(session.sent().empty());
    CHECK_FALSE(session.client.own_ready());
}

TEST_CASE("the host closes the game", "[lobby][client]") {
    Session session;
    session.join();
    session.host(lobby::bare(Opcode::GAME_CLOSED));
    CHECK(session.client.end() == End::GAME_CLOSED);
}

TEST_CASE("messages the lobby leaves alone", "[lobby][client]") {
    Session session;
    session.join();
    session.host(lobby::bare(Opcode::TEAM_REFUSED));
    session.host(lobby::bare(static_cast<Opcode>(99)));
    session.host(hex("2A"));
    session.host(Bytes{});
    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.sent().empty());
}

TEST_CASE("pings get pongs, and a message too long is skipped", "[lobby][client]") {
    Session session;
    session.join();
    const Bytes ping{3, 0, 4, 0};
    Bytes stream = ping;
    const Bytes huge = wh::protocol::framing::frame(wh::protocol::framing::Channel::LOBBY, Bytes(65000));
    stream.insert(stream.end(), huge.begin(), huge.end());
    const Bytes closed = framed(lobby::bare(Opcode::GAME_CLOSED));
    stream.insert(stream.end(), closed.begin(), closed.end());

    session.client.received(stream, 1);
    CHECK(session.client.take_outgoing() == Bytes{4, 0, 4, 0});
    CHECK(session.client.end() == End::GAME_CLOSED);
}

TEST_CASE("the lobby's messages that came with the scheme", "[lobby][client]") {
    Session session;
    session.client.connected(0);
    session.host(lobby::accepted(500));
    session.host(lobby::player_list(player_list()));
    Bytes stream = framed(lobby::builtin_scheme(2));
    const Bytes ready = framed(lobby::ready_flag({.ready = 1, .row = 0}));
    stream.insert(stream.end(), ready.begin(), ready.end());

    session.client.received(stream, 1);
    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.client.rows()[0][lobby::row::READY] == 1);
}

TEST_CASE("leaving, losing the connection, and what comes after", "[lobby][client]") {
    Session lost;
    lost.join();
    lost.client.connection_lost();
    CHECK(lost.client.end() == End::CONNECTION_LOST);
    lost.client.leave();
    CHECK(lost.client.end() == End::CONNECTION_LOST);
    lost.host(lobby::bare(Opcode::GAME_CLOSED));
    CHECK(lost.client.end() == End::CONNECTION_LOST);
    CHECK_FALSE(lost.client.press_ready());

    Session left;
    left.client.connected(0);
    left.client.leave();
    CHECK(left.client.end() == End::LEFT);
    left.client.tick(1000000);
    CHECK(left.client.end() == End::LEFT);
}

namespace {

namespace framing = wh::protocol::framing;

// A guest in the lobby besides the host and this player, with a team.
Join with_guest() {
    Join join;
    join.list.rows[2] = player_row("Guest", {});
    join.list.players = 3;
    join.teams.push_back({.slot = 3, .team = team_data("Guest team", 2, 1)});
    return join;
}

// The host started and this player was ready: the round's stream handed
// over, then played.
void play_round(Session& session, const lobby::RoundOver& over) {
    session.ready_up();
    session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(session.client.end() == End::STARTED);
    session.client.round_played(session.client.hand_over(), over, 2);
}

// Every present row back from the round, as the host's RETURNED_ROWS says.
void all_back(Session& session) {
    lobby::ReturnedRows rows{};
    rows[0] = 1;
    rows[OWN_ROW] = 1;
    rows[2] = 1;
    session.host(lobby::returned_rows(rows));
    REQUIRE(session.client.everyone_back());
}

}  // namespace

TEST_CASE("after a round the end screen reports the winner and waits for every player back", "[lobby][client]") {
    Session session;
    session.join(with_guest());
    play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = true});
    CHECK(session.client.step() == Step::END_SCREEN);
    CHECK(session.client.end() == End::NONE);
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::ROUND_WINNER, 3)});

    // The win counts for the teams of the winner's colour (3), not the
    // guest's (1).
    const auto teams = session.client.teams();
    REQUIRE(teams.size() == 2);
    CHECK(teams[0].data[lobby::team::WINS] == 1);
    CHECK(teams[1].data[lobby::team::WINS] == 0);

    // Nobody is back yet: the ready button waits.
    CHECK_FALSE(session.client.everyone_back());
    CHECK_FALSE(session.client.can_press_ready());
    CHECK_FALSE(session.client.press_ready());

    // The host calls: it is back, and this player answers until it is marked.
    session.host(lobby::word_message(Opcode::RETURN_CALL, 0));
    CHECK(session.client.rows()[0][lobby::row::LOADED] == 1);
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::RETURNED, OWN_ROW)});
    lobby::ReturnedRows rows{};
    rows[0] = 1;
    rows[OWN_ROW] = 1;
    session.host(lobby::returned_rows(rows));
    CHECK_FALSE(session.client.everyone_back());
    session.host(lobby::word_message(Opcode::RETURN_CALL, 0));
    CHECK(session.sent().empty());

    rows[2] = 1;
    session.host(lobby::returned_rows(rows));
    CHECK(session.client.everyone_back());

    // The button flips the ready flag as the round left it.
    REQUIRE(session.client.can_press_ready());
    REQUIRE(session.client.press_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = OWN_ROW})});
    CHECK_FALSE(session.client.can_press_ready());
    session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
    REQUIRE(session.client.press_ready());
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));

    // The host starts the next round.
    session.host(lobby::start_game({.seed = 10, .logic_version = 500}));
    CHECK(session.client.end() == End::STARTED);
    CHECK(session.client.next_round());
    CHECK(session.client.start() == lobby::StartGame{.seed = 10, .logic_version = 500});
}

TEST_CASE("after a later round the end screen clears every ready flag and tells no one, unless the match is over",
          "[lobby][client]") {
    Session session;
    session.join(with_guest());
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    session.host(lobby::ready_flag({.ready = 1, .row = 2}));
    play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    session.sent();
    all_back(session);

    // The first round keeps the flags: the host's start is taken at once.
    session.host(lobby::start_game({.seed = 10, .logic_version = 500}));
    REQUIRE(session.client.end() == End::STARTED);
    REQUIRE(session.client.next_round());
    const auto ready_rows = [&session] {
        return std::ranges::count_if(session.client.rows(),
                                     [](const lobby::PlayerRow& player) { return player[lobby::row::READY] != 0; });
    };
    CHECK(ready_rows() == 3);

    SECTION("the match goes on") {
        session.client.round_played(session.client.hand_over(),
                                    {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false}, 3);
        REQUIRE(session.client.step() == Step::END_SCREEN);
        CHECK(ready_rows() == 0);
        CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::ROUND_WINNER, -1)});

        // The next start waits for the button.
        all_back(session);
        session.host(lobby::start_game({.seed = 11, .logic_version = 500}));
        CHECK(session.client.start_pending());
        CHECK(session.client.end() == End::NONE);
        REQUIRE(session.client.press_ready());
        CHECK(session.client.end() == End::STARTED);
        CHECK(session.sent().empty());
    }

    SECTION("the button readies the player before the next start") {
        session.client.round_played(session.client.hand_over(),
                                    {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false}, 3);
        session.sent();
        all_back(session);
        REQUIRE(session.client.press_ready());
        CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
        session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
        session.host(lobby::start_game({.seed = 11, .logic_version = 500}));
        CHECK_FALSE(session.client.start_pending());
        CHECK(session.client.end() == End::STARTED);
    }

    SECTION("the match is over") {
        session.client.round_played(session.client.hand_over(),
                                    {.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = -1, .counted = false}, 3);
        REQUIRE(session.client.step() == Step::MATCH_OVER);
        CHECK(ready_rows() == 3);
    }
}

TEST_CASE("away lasts through a round, and the lobby back readies the player once the host is ready",
          "[lobby][client]") {
    Session session;
    session.join(with_guest());
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    session.client.go_away();
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
    session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(session.client.end() == End::STARTED);
    session.client.round_played(session.client.hand_over(),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false}, 2);
    REQUIRE(session.client.step() == Step::END_SCREEN);
    // WA.exe's away pass as the match ends finds the player ready still: only
    // the round's winner goes.
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::ROUND_WINNER, -1)});

    session.host(lobby::bare(Opcode::BACK_TO_LOBBY));
    REQUIRE(session.client.step() == Step::LOBBY);
    CHECK(session.client.away());
    // The lobby cleared every ready flag, the host's too, and said nothing.
    CHECK_FALSE(session.client.own_ready());
    CHECK(std::ranges::none_of(session.client.rows(),
                               [](const lobby::PlayerRow& player) { return player[lobby::row::READY] != 0; }));
    CHECK(session.sent().empty());

    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
}

TEST_CASE("a join stays admitted past the lobby: between rounds and once the game is gone", "[lobby][client]") {
    const lobby::RoundEnd end = GENERATE(lobby::RoundEnd::NEXT_ROUND, lobby::RoundEnd::MATCH_OVER);
    Session session;
    session.join();
    REQUIRE(session.client.admitted());

    play_round(session, {.end = end, .winner_alliance = -1, .counted = false});
    REQUIRE(session.client.step() != Step::LOBBY);
    CHECK(session.client.admitted());

    session.client.connection_lost();
    REQUIRE(session.client.step() == Step::ENDED);
    CHECK(session.client.admitted());
}

TEST_CASE("the end screen's start while this player is not ready waits for the button", "[lobby][client]") {
    Session session;
    session.join();
    play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    session.sent();
    CHECK(session.client.teams()[0].data[lobby::team::WINS] == 0);
    session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
    session.host(lobby::start_game({.seed = 10, .logic_version = 500}));
    CHECK(session.client.step() == Step::END_SCREEN);
    CHECK(session.client.start_pending());

    // A pending start does not wait for the players.
    REQUIRE(session.client.can_press_ready());
    REQUIRE(session.client.press_ready());
    CHECK(session.client.end() == End::STARTED);
    CHECK(session.client.next_round());
    CHECK(session.sent().empty());
}

TEST_CASE("the end screen's other messages", "[lobby][client]") {
    Session session;

    SECTION("a player leaving takes their row and teams, and this player's ready") {
        session.join(with_guest());
        play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 1, .counted = true});
        session.sent();
        CHECK(session.client.teams()[1].data[lobby::team::WINS] == 1);
        REQUIRE(session.client.own_ready());
        session.host(lobby::player_left(2));
        CHECK(session.client.player_count() == 2);
        CHECK(session.client.teams().size() == 1);
        CHECK_FALSE(session.client.own_ready());
        CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = OWN_ROW})});
        session.host(lobby::player_left(13));
        CHECK(session.sent().empty());
    }

    SECTION("back to the host's lobby: the wins cleared") {
        session.join();
        play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = true});
        session.host(lobby::bare(Opcode::BACK_TO_LOBBY));
        CHECK(session.client.step() == Step::LOBBY);
        CHECK(session.client.teams()[0].data[lobby::team::WINS] == 0);
        // The lobby took the ready flag back: the player readies again.
        CHECK_FALSE(session.client.own_ready());
        REQUIRE(session.client.press_ready());
        session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
        session.host(lobby::start_game({.seed = 11, .logic_version = 500}));
        CHECK(session.client.end() == End::STARTED);
        CHECK_FALSE(session.client.next_round());
    }

    SECTION("the host takes a quit") {
        session.join();
        play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false});
        session.host(lobby::word_message(Opcode::QUIT_TAKEN, 0));
        CHECK(session.client.end() == End::QUIT_TAKEN);
    }

    SECTION("the base's messages: chat, and the host closing the game") {
        session.join();
        play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false});
        session.host(lobby::returned_rows({}));
        session.host(lobby::chat("GRP:Host:All:again?"));
        CHECK(session.client.chat().back().text == "again?");
        session.host(hex("2A"));
        session.host(hex("26 00 01"));
        CHECK(session.client.step() == Step::END_SCREEN);
        session.host(lobby::bare(Opcode::GAME_CLOSED));
        CHECK(session.client.end() == End::GAME_CLOSED);
    }
}

TEST_CASE("a lobby message kept in the game too large for the lobby holds back the ones after it", "[lobby][client]") {
    Session session;
    session.join();
    session.ready_up();
    session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(session.client.end() == End::STARTED);

    // In the game the round's session reads the stream, which keeps the lobby
    // messages that arrive: one too large for the lobby's receive, a chat.
    framing::Receiver stream = session.client.hand_over();
    stream.set_channel(framing::Channel::GAME);
    stream.push(framing::frame(framing::Channel::LOBBY, Bytes(lobby::MAX_MESSAGE_SIZE)));
    stream.push(framed(lobby::chat("GRP:Host:All:gg")));
    CHECK_FALSE(stream.receive(0x40B).has_value());
    REQUIRE(stream.kept_count() == 2);

    // Back on the end screen the large one stays kept, and the chat behind it
    // with it, however many times the lobby reads.
    const std::size_t lines = session.client.chat().size();
    session.client.round_played(std::move(stream),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false}, 2);
    CHECK(session.client.step() == Step::END_SCREEN);
    session.host(lobby::bare(Opcode::GAME_CLOSED));
    CHECK(session.client.chat().size() == lines);
    CHECK(session.client.end() == End::NONE);
}

TEST_CASE("an old lobby's end screen does not go back to the lobby", "[lobby][client]") {
    Session session;
    session.join({.version = 66});
    session.ready_up();
    // A start at the lobby's own version keeps it at 66.
    session.host(lobby::start_game({.seed = 9, .logic_version = 66}));
    REQUIRE(session.client.end() == End::STARTED);
    REQUIRE(session.client.version() == 66);
    session.client.round_played(session.client.hand_over(),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false}, 2);
    session.host(lobby::bare(Opcode::BACK_TO_LOBBY));
    CHECK(session.client.step() == Step::END_SCREEN);
}

TEST_CASE("the match-over screen", "[lobby][client]") {
    Session session;
    session.join(with_guest());
    play_round(session, {.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = -1, .counted = false});
    CHECK(session.client.step() == Step::MATCH_OVER);
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::MATCH_WINNER, -1)});
    CHECK_FALSE(session.client.can_press_ready());
    CHECK_FALSE(session.client.press_ready());

    // What it takes: chat, a player leaving (no ready taken back), the call
    // and the rows back.
    session.host(lobby::chat("GRP:Host:All:gg"));
    CHECK(session.client.chat().back().text == "gg");
    session.host(lobby::player_left(2));
    session.host(lobby::player_left(13));
    CHECK(session.client.teams().size() == 1);
    CHECK(session.client.own_ready());
    session.host(lobby::word_message(Opcode::RETURN_CALL, 0));
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::RETURNED, OWN_ROW)});
    lobby::ReturnedRows rows{};
    rows[0] = 1;
    rows[OWN_ROW] = 1;
    session.host(lobby::returned_rows(rows));
    CHECK(session.client.everyone_back());

    // What it leaves alone: a start, a ready flag, the game closing.
    session.host(lobby::start_game({.seed = 10, .logic_version = 500}));
    session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
    session.host(lobby::bare(Opcode::GAME_CLOSED));
    session.host(hex("00"));
    CHECK(session.client.step() == Step::MATCH_OVER);
    CHECK(session.client.own_ready());

    // The host goes back to its lobby; the next start is a new match's.
    session.host(lobby::bare(Opcode::BACK_TO_LOBBY));
    CHECK(session.client.step() == Step::LOBBY);
    CHECK_FALSE(session.client.own_ready());
    REQUIRE(session.client.press_ready());
    session.host(lobby::ready_flag({.ready = 1, .row = OWN_ROW}));
    session.host(lobby::start_game({.seed = 11, .logic_version = 500}));
    CHECK(session.client.end() == End::STARTED);
    CHECK_FALSE(session.client.next_round());
}

TEST_CASE("between rounds the chat box sends, and away readies the player as the host turns ready on the end screen",
          "[lobby][client]") {
    const lobby::RoundEnd end = GENERATE(lobby::RoundEnd::NEXT_ROUND, lobby::RoundEnd::MATCH_OVER);
    Session session;
    session.join(with_guest());
    play_round(session, {.end = end, .winner_alliance = -1, .counted = false});
    session.sent();

    session.client.say("GLB:Me:ALL:gg");
    CHECK(session.sent() == std::vector<Bytes>{lobby::chat("GLB:Me:ALL:gg")});
    CHECK(session.client.chat().back().text == "gg");

    // The host isn't ready: away sends nothing yet.
    session.client.go_away();
    CHECK(session.client.away());
    CHECK(session.sent().empty());

    // The first round keeps the player ready, so the host's ready finds
    // nothing to change.
    REQUIRE(session.client.own_ready());
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    CHECK(session.sent().empty());

    // The match-over screen takes no ready flag.
    session.host(lobby::ready_flag({.ready = 0, .row = OWN_ROW}));
    session.host(lobby::ready_flag({.ready = 0, .row = 0}));
    session.host(lobby::ready_flag({.ready = 1, .row = 0}));
    if (end == lobby::RoundEnd::NEXT_ROUND) {
        CHECK(session.sent() == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = OWN_ROW})});
    } else {
        CHECK(session.sent().empty());
    }
}

TEST_CASE("leaving between rounds", "[lobby][client]") {
    Session end_screen;
    end_screen.join();
    play_round(end_screen, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false});
    end_screen.sent();
    end_screen.client.leave();
    CHECK(end_screen.client.end() == End::LEFT);
    CHECK(end_screen.sent() == std::vector<Bytes>{lobby::word_message(Opcode::QUITTING, OWN_ROW)});

    Session match_over;
    match_over.join();
    play_round(match_over, {.end = lobby::RoundEnd::MATCH_OVER, .winner_alliance = 3, .counted = false});
    match_over.sent();
    match_over.client.leave();
    CHECK(match_over.client.end() == End::LEFT);
    CHECK(match_over.sent().empty());

    Session lost;
    lost.join();
    play_round(lost, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = false});
    lost.client.connection_lost();
    CHECK(lost.client.end() == End::CONNECTION_LOST);
}

TEST_CASE("an unfinished round ends the client, and a round is played only after a start", "[lobby][client]") {
    Session session;
    session.join();
    session.client.round_played(framing::Receiver(framing::Channel::LOBBY),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = true}, 1);
    CHECK(session.client.step() == Step::LOBBY);
    CHECK(session.sent().empty());

    play_round(session, {.end = lobby::RoundEnd::UNFINISHED, .winner_alliance = 3, .counted = true});
    CHECK(session.client.step() == Step::ENDED);
    CHECK(session.client.end() == End::ROUND_UNFINISHED);
    CHECK(session.client.teams()[0].data[lobby::team::WINS] == 0);
    CHECK(session.sent().empty());
    session.client.round_played(framing::Receiver(framing::Channel::LOBBY),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 3, .counted = true}, 1);
    CHECK(session.client.end() == End::ROUND_UNFINISHED);
}

TEST_CASE("the lobby's messages kept while the round played come once it is over", "[lobby][client]") {
    Session session;
    session.join();
    session.ready_up();
    session.host(lobby::start_game({.seed = 9, .logic_version = 500}));
    REQUIRE(session.client.end() == End::STARTED);

    // During the round the stream is on the game's channel: a lobby message
    // waits there.
    framing::Receiver stream = session.client.hand_over();
    stream.set_channel(framing::Channel::GAME);
    stream.push(framed(lobby::word_message(Opcode::RETURN_CALL, 0)));
    CHECK_FALSE(stream.receive(64).has_value());
    REQUIRE(stream.kept_count() == 1);
    static_cast<void>(stream.take_replies());

    session.client.round_played(std::move(stream),
                                {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = false}, 3);
    CHECK(session.sent() == std::vector<Bytes>{lobby::word_message(Opcode::ROUND_WINNER, 0),
                                               lobby::word_message(Opcode::RETURNED, OWN_ROW)});
}

namespace {

// A team of the player's store, as the team store leaves it in memory.
lobby::StoredTeam stored_team(std::string_view name) {
    lobby::StoredTeam team{};
    team[lobby::stored::IN_USE] = 1;
    put_text(team, lobby::stored::NAME, name);
    put_text(team, lobby::stored::WORM_NAMES, "Worm");
    return team;
}

// The names of the player's own teams in the lobby, and their slots.
std::vector<std::string> own_teams(const lobby::Client& client) {
    std::vector<std::string> names;
    for (const lobby::LobbyTeam& team : client.teams()) {
        if (static_cast<std::int8_t>(team.data[lobby::team::OWNER]) == client.own_row()) {
            names.push_back(lobby::team_text(team.data, lobby::team::NAME));
        }
    }

    return names;
}

std::vector<std::size_t> own_slots(const lobby::Client& client) {
    std::vector<std::size_t> slots;
    for (const lobby::LobbyTeam& team : client.teams()) {
        if (static_cast<std::int8_t>(team.data[lobby::team::OWNER]) == client.own_row()) {
            slots.push_back(team.slot);
        }
    }

    return slots;
}

}  // namespace

TEST_CASE("the player's own team brought in and taken back", "[lobby][client]") {
    Session session;
    session.join();
    CHECK(own_teams(session.client).empty());

    const lobby::StoredTeam robaki = stored_team("Robaki");
    REQUIRE(session.client.bring_team(4, robaki));
    CHECK(session.sent() == std::vector<Bytes>{lobby::bring_team(OWN_ROW, 4, robaki)});
    CHECK(session.client.team_on_its_way());
    // One at a time.
    CHECK_FALSE(session.client.bring_team(5, stored_team("Other")));
    CHECK(session.sent().empty());

    // An echo of another place is not this one.
    session.host(lobby::bring_team(OWN_ROW, 5, robaki));
    CHECK(session.client.teams().size() == 1);

    session.host(lobby::bring_team(OWN_ROW, 4, robaki));
    REQUIRE(session.client.teams().size() == 2);
    CHECK(own_teams(session.client) == std::vector<std::string>{"Robaki"});
    CHECK_FALSE(session.client.team_on_its_way());
    CHECK_FALSE(session.client.team_refused());
    const lobby::TeamData mine = session.client.teams()[1].data;
    CHECK(mine[lobby::team::OWNER] == OWN_ROW);
    CHECK(mine[lobby::team::WORMS] == 3);
    CHECK(lobby::team_text(mine, lobby::team::WORM_NAMES) == "Worm");

    // A name already in the game does not go.
    CHECK_FALSE(session.client.bring_team(4, robaki));

    // The host's team is not the player's to take back.
    const std::size_t slot = session.client.teams()[1].slot;
    CHECK_FALSE(session.client.take_back_team(session.client.teams()[0].slot));
    CHECK(session.sent().empty());
    REQUIRE(session.client.take_back_team(slot));
    CHECK(session.sent() == std::vector<Bytes>{lobby::take_back_team("Robaki")});
    session.host(lobby::take_back_team("Robaki"));
    CHECK(own_teams(session.client).empty());
    CHECK_FALSE(session.client.take_back_team(slot));
    CHECK(session.sent().empty());
}

TEST_CASE("the player brings several teams, and takes back the one clicked", "[lobby][client]") {
    Session session;
    session.join();
    for (const std::string_view name : {"Robaki", "Krety", "Mrowki"}) {
        CAPTURE(name);
        const lobby::StoredTeam team = stored_team(name);
        REQUIRE(session.client.bring_team(2, team));
        session.host(lobby::bring_team(OWN_ROW, 2, team));
        REQUIRE_FALSE(session.client.team_on_its_way());
    }
    REQUIRE(own_teams(session.client) == std::vector<std::string>{"Robaki", "Krety", "Mrowki"});
    session.sent();

    // The middle one, not the first.
    REQUIRE(session.client.take_back_team(own_slots(session.client)[1]));
    CHECK(session.sent() == std::vector<Bytes>{lobby::take_back_team("Krety")});
    session.host(lobby::take_back_team("Krety"));
    CHECK(own_teams(session.client) == std::vector<std::string>{"Robaki", "Mrowki"});

    // A slot past the lobby's, and one no team is in.
    CHECK_FALSE(session.client.take_back_team(lobby::TEAM_SLOTS));
    CHECK_FALSE(session.client.take_back_team(lobby::TEAM_SLOTS - 1));
    CHECK(session.sent().empty());
}

TEST_CASE("between rounds, the player's team isn't taken back", "[lobby][client]") {
    Session session;
    session.join();
    const lobby::StoredTeam robaki = stored_team("Robaki");
    REQUIRE(session.client.bring_team(2, robaki));
    session.host(lobby::bring_team(OWN_ROW, 2, robaki));
    REQUIRE(own_slots(session.client).size() == 1);
    const std::size_t slot = own_slots(session.client)[0];
    session.sent();

    play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    REQUIRE(session.client.step() == Step::END_SCREEN);
    session.sent();
    CHECK_FALSE(session.client.take_back_team(slot));
    CHECK(session.sent().empty());
}

TEST_CASE("a team brought from a store place of 128 or over is the player's own too", "[lobby][client]") {
    Session session;
    session.join();
    const lobby::StoredTeam robaki = stored_team("Robaki");
    REQUIRE(session.client.bring_team(200, robaki));
    session.host(lobby::bring_team(OWN_ROW, 200, robaki));
    REQUIRE(session.client.teams().size() == 2);
    CHECK(own_teams(session.client) == std::vector<std::string>{"Robaki"});
    CHECK_FALSE(session.client.team_on_its_way());
}

TEST_CASE("a team the host refuses, or another player's of its name", "[lobby][client]") {
    Session session;
    auto list = player_list();
    list.rows[2] = player_row("Guest", {});
    session.join({.list = list});

    REQUIRE(session.client.bring_team(0, stored_team("Robaki")));
    session.host(lobby::bare(Opcode::TEAM_REFUSED));
    CHECK_FALSE(session.client.team_on_its_way());
    CHECK(session.client.team_refused());
    // A refusal with nothing on its way changes nothing.
    session.host(lobby::bare(Opcode::TEAM_REFUSED));
    CHECK(session.client.team_refused());

    // Brought again: the guest's team of that name comes first.
    REQUIRE(session.client.bring_team(0, stored_team("Robaki")));
    CHECK_FALSE(session.client.team_refused());
    session.sent();
    session.host(lobby::team_added(2, team_data("Robaki", 2)));
    CHECK_FALSE(session.client.team_on_its_way());
    CHECK(session.client.team_refused());
    CHECK(own_teams(session.client).empty());
    CHECK(session.client.teams().size() == 2);

    // Another name of the guest's leaves the one on its way.
    REQUIRE(session.client.bring_team(1, stored_team("Pirates")));
    session.host(lobby::team_added(2, team_data("Ninjas", 2)));
    CHECK(session.client.team_on_its_way());
}

TEST_CASE("a team on its way when the host starts is forgotten with the lobby", "[lobby][client]") {
    Session session;
    session.join(with_guest());
    REQUIRE(session.client.bring_team(0, stored_team("Robaki")));
    session.host(lobby::bare(Opcode::TEAM_REFUSED));
    REQUIRE(session.client.team_refused());
    REQUIRE(session.client.bring_team(1, stored_team("Pirates")));
    REQUIRE(session.client.team_on_its_way());
    session.sent();

    play_round(session, {.end = lobby::RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK_FALSE(session.client.team_on_its_way());
    CHECK_FALSE(session.client.team_refused());
    // The end screen takes no echo of it.
    session.host(lobby::team_added(OWN_ROW, team_data("Pirates", OWN_ROW)));
    CHECK(own_teams(session.client).empty());

    // Back in the lobby a team is brought again.
    session.host(lobby::bare(Opcode::BACK_TO_LOBBY));
    REQUIRE(session.client.step() == Step::LOBBY);
    CHECK(session.client.bring_team(1, stored_team("Pirates")));
}

TEST_CASE("when a team cannot be brought", "[lobby][client]") {
    const lobby::StoredTeam robaki = stored_team("Robaki");
    SECTION("before the lobby") {
        Session session;
        CHECK_FALSE(session.client.bring_team(0, robaki));
        CHECK_FALSE(session.client.take_back_team(0));
    }

    SECTION("every slot taken") {
        Session session;
        Join join;
        join.teams.clear();

        for (std::int32_t slot = 0; slot < 6; ++slot) {
            join.teams.push_back({.slot = slot, .team = team_data(std::format("T{}", slot), 0)});
        }

        session.join(join);
        CHECK_FALSE(session.client.bring_team(0, robaki));
    }

    SECTION("an old build's 18 worms") {
        // A bare ACCEPTED: an old build's lobby (version 1).
        Session session;
        auto list = player_list();
        list.rows[0] = {};
        list.rows[2] = player_row("Guest", {});
        session.client.connected(0);
        session.host(lobby::bare(Opcode::ACCEPTED));
        session.host(lobby::player_list(list));

        for (std::int32_t slot = 0; slot < 3; ++slot) {
            auto team = team_data(std::format("T{}", slot), 2);
            team[lobby::team::WORMS] = 6;
            session.host(lobby::team_message({.slot = slot, .team = team}));
        }

        session.host(lobby::builtin_scheme(1));
        REQUIRE(session.client.version() == 1);
        CHECK_FALSE(session.client.bring_team(0, robaki));

        // The guest gone with their teams, a team goes again.
        session.host(lobby::player_left(2));
        REQUIRE(session.client.teams().empty());
        CHECK(session.client.bring_team(0, robaki));
    }
}
