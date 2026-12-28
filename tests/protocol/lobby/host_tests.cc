// SPDX-License-Identifier: GPL-3.0-or-later
// wh::protocol::lobby::Host against players played by the test, message by
// message as WA.exe's clients send them, and against lobby::Client.
#include <wh/protocol/lobby/host.hh>

#include <support/bytes_text.hh>
#include <support/lobby.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <format>
#include <initializer_list>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace lobby = wh::protocol::lobby;
namespace framing = wh::protocol::framing;
using lobby::Opcode;
using lobby::Readiness;
using lobby::SlotStep;
using wh::protocol::test::Bytes;
using wh::protocol::test::chained_blob;
using wh::protocol::test::FakeSchemes;
using wh::protocol::test::framed;
using wh::protocol::test::hex;
using wh::protocol::test::map_name;
using wh::protocol::test::messages_of;

namespace {

// 127.0.0.1 as the socket's address holds it.
constexpr std::uint32_t LOOPBACK = 0x0100007F;
constexpr std::array<std::size_t, lobby::HOST_SLOTS> ALL_SENT{};
constexpr std::uint32_t FIRST_VERSION_BASE = 16000000;
constexpr std::uint32_t THIRD_VERSION_BASE = 17000000;

void put_text(std::span<std::uint8_t> bytes, std::size_t at, std::string_view text) {
    std::ranges::transform(text, bytes.begin() + static_cast<std::ptrdiff_t>(at),
                           [](char letter) { return static_cast<std::uint8_t>(letter); });
}

lobby::HostOptions host_options() {
    lobby::HostOptions options;
    options.nick = "Host";
    options.scheme = {.builtin = 5, .modified = false, .body = {}};
    options.map.named = map_name("Generated");
    return options;
}

// A join request as a client of logic version `version` sends it.
Bytes join(std::string_view nick, std::int32_t version = 500, std::string_view game_id = "extern") {
    lobby::JoinBlock block{};
    block[0] = FIRST_VERSION_BASE + static_cast<std::uint32_t>(version);
    block[1] = block[0];
    block[2] = THIRD_VERSION_BASE + static_cast<std::uint32_t>(version);
    return lobby::join_request(nick, game_id, block);
}

const lobby::VersionBlob CLIENT_BLOB = lobby::encode_version_info({});

Bytes player_info(std::string_view nick, const lobby::VersionBlob& blob = CLIENT_BLOB, std::uint8_t flag = 1) {
    return lobby::player_info({.nick = std::string(nick), .blob = blob, .flag = flag, .league = "", .league_byte = 0});
}

lobby::TeamData team_data(std::string_view name, std::int8_t owner) {
    lobby::TeamData data{};
    data[lobby::team::OWNER] = static_cast<std::uint8_t>(owner);
    put_text(data, lobby::team::NAME, name);
    data[lobby::team::WORMS] = 4;
    data[lobby::team::ACTIVE] = 1;
    return data;
}

lobby::RefusedPlayer refused(std::string_view nick, lobby::Refusal refusal) {
    return {.nick = std::string(nick), .address = LOOPBACK, .refusal = refusal};
}

// The host and the players the test plays, slot by slot.
class Lobby {
public:
    explicit Lobby(lobby::HostOptions options = host_options()) : host(std::move(options), schemes) {}

    void from(std::size_t slot, const Bytes& message) { host.received(slot, framed(message)); }

    std::vector<Bytes> to(std::size_t slot) { return messages_of(host.take_outgoing(slot)); }

    // A player up to the host's ACCEPTED, which is taken.
    std::size_t accepted(std::string_view nick, std::int32_t version = 500) {
        const std::size_t slot = host.accept(LOOPBACK).value();
        from(slot, join(nick, version));
        REQUIRE(to(slot) == std::vector<Bytes>{lobby::accepted(500)});
        return slot;
    }

    // A player in the lobby; what every slot was sent is taken.
    std::size_t joined(std::string_view nick, std::int32_t version = 500,
                       const lobby::VersionBlob& blob = CLIENT_BLOB) {
        const std::size_t slot = accepted(nick, version);
        from(slot, player_info(nick, blob));
        REQUIRE(host.step(slot) == SlotStep::LOBBY);
        clear();
        return slot;
    }

    // A player's team in the lobby; what every slot was sent is taken.
    void team(std::size_t slot, std::string_view name) {
        from(slot, lobby::team_added(host.row_of(slot), team_data(name, 0)));
        clear();
    }

    void clear() {
        for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
            static_cast<void>(host.take_outgoing(slot));
        }
    }

    FakeSchemes schemes;
    lobby::Host host;
};

}  // namespace

TEST_CASE("the host's own row", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.nick = "A host with a long nick";
    options.flag = 12;
    options.league_byte = 3;
    const Lobby lobby(options);

    const lobby::PlayerRow& own = lobby.host.rows()[0];
    CHECK(lobby::row_text(own, lobby::row::NICK) == "A host with a lo");
    CHECK(std::ranges::equal(std::span(own).subspan(lobby::row::BLOB, lobby::VERSION_BLOB_SIZE), CLIENT_BLOB));
    CHECK(own[lobby::row::MACHINE] == 0xFF);
    CHECK(own[lobby::row::MACHINE + 1] == 0xFF);
    CHECK(own[lobby::row::FLAG] == 12);
    CHECK(own[lobby::row::PRESENT] == 1);
    CHECK(own[lobby::row::LOADED] == 1);
    CHECK(own[lobby::row::READY] == 0);
    CHECK(own[lobby::row::LEAGUE_BYTE] == 3);
    CHECK(lobby.host.player_count() == 1);
    CHECK(lobby.host.team_count() == 0);
    CHECK(lobby.host.teams().empty());
    CHECK(lobby.host.scheme().builtin == 5);
    CHECK(lobby.host.map().named == map_name("Generated"));
}

TEST_CASE("a player joins, message by message", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    CHECK(slot == 0);
    CHECK(lobby.host.step(slot) == SlotStep::JOINING);
    CHECK(lobby.host.row_of(slot) == -1);

    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
    CHECK(lobby.host.step(slot) == SlotStep::ACCEPTED);
    CHECK(lobby.host.version_of(slot) == 500);

    lobby.from(slot, player_info("Worm"));
    CHECK(lobby.host.step(slot) == SlotStep::LOBBY);
    CHECK(lobby.host.row_of(slot) == 1);
    CHECK(lobby.host.player_count() == 2);

    // The player's row: the blob as the host rewrites it, the slot.
    const lobby::PlayerRow& added = lobby.host.rows()[1];
    CHECK(lobby::row_text(added, lobby::row::NICK) == "Worm");
    const lobby::VersionRecord record =
        lobby::decode_version_info(std::span(added).subspan(lobby::row::BLOB, lobby::VERSION_BLOB_SIZE));
    CHECK(record.normalised);
    CHECK(record.version == 500);
    CHECK(record.address == LOOPBACK);
    CHECK(added[lobby::row::MACHINE] == 0);
    CHECK(added[lobby::row::FLAG] == 1);
    CHECK(added[lobby::row::PRESENT] == 1);
    CHECK(added[lobby::row::LOADED] == 1);

    // The lobby as it is, then the scheme and the map; the player's own
    // joining goes to the others only.
    const lobby::PlayerList list{.own_row = 1, .rows = lobby.host.rows(), .players = 2, .unknown_1 = 0, .teams = 0};
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::player_list(list), lobby::builtin_scheme(5),
                                               lobby::map_descriptor(map_name("Generated"))});

    const std::size_t second = lobby.host.accept(LOOPBACK).value();
    CHECK(second == 1);
    lobby.from(second, join("Guest"));
    static_cast<void>(lobby.to(second));
    lobby.from(second, player_info("Guest", chained_blob(hex("02 00 7C 04"))));
    CHECK(lobby.host.row_of(second) == 2);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::player_joined(
                                {.nick = "Guest",
                                 .blob = lobby::host_version_blob(chained_blob(hex("02 00 7C 04")), 500, LOOPBACK),
                                 .flag = 1,
                                 .machine = 1,
                                 .league = "",
                                 .league_byte = 0})});
    const auto welcome = lobby.to(second);
    REQUIRE(welcome.size() == 3);
    CHECK(welcome[0] ==
          lobby::player_list({.own_row = 2, .rows = lobby.host.rows(), .players = 3, .unknown_1 = 0, .teams = 0}));
}

TEST_CASE("a join the host refuses, and the next one it takes", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    SECTION("a wrong game id, then GAME_FULL") {
        lobby.from(slot, join("Worm", 500, "4321"));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_GAME_ID), lobby::bare(Opcode::GAME_FULL)});
        CHECK(lobby.host.take_refused() ==
              std::vector<lobby::RefusedPlayer>{refused("Worm", lobby::Refusal::WRONG_GAME_ID)});
    }

    SECTION("a wrong game id from a nick the host would refuse, which isn't kept") {
        lobby.from(slot, join("a\nb", 500, "4321"));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_GAME_ID), lobby::bare(Opcode::GAME_FULL)});
        CHECK(lobby.host.take_refused() ==
              std::vector<lobby::RefusedPlayer>{refused("", lobby::Refusal::WRONG_GAME_ID)});
    }

    SECTION("a nick in use, not allowed, or with no end") {
        const std::string nick =
            GENERATE(std::string("Host"), std::string("a:b"), std::string("a\nb"), std::string(17, 'x'));
        lobby::JoinBlock block{};
        block[0] = FIRST_VERSION_BASE + 500;
        Bytes message = lobby::join_request(nick, "extern", block);

        if (nick.size() == 17) {
            std::fill_n(message.begin() + 2, 17, std::uint8_t{'x'});
        }

        lobby.from(slot, message);
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::NICK_REFUSED)});
        // The host's own nick is in use. A nick the host doesn't take isn't
        // kept, and a nick with no end is none.
        const lobby::RefusedPlayer expected =
            nick == "Host" ? refused("Host", lobby::Refusal::NICK_TAKEN) : refused("", lobby::Refusal::NICK_NOT_VALID);
        CHECK(lobby.host.take_refused() == std::vector<lobby::RefusedPlayer>{expected});
    }

    CHECK(lobby.host.step(slot) == SlotStep::JOINING);
    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
    // A player taken is none turned away, and the list was taken.
    CHECK(lobby.host.take_refused().empty());
}

TEST_CASE("the host keeps the last 100 players it turned away", "[lobby][host]") {
    constexpr std::size_t KEPT = 100;
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    // A wrong game id leaves the slot open for the next join.
    for (std::size_t index = 0; index <= KEPT; ++index) {
        lobby.from(slot, join(std::format("W{}", index), 500, "4321"));
    }

    const std::vector<lobby::RefusedPlayer> kept = lobby.host.take_refused();
    REQUIRE(kept.size() == KEPT);
    CHECK(kept.front() == refused("W1", lobby::Refusal::WRONG_GAME_ID));
    CHECK(kept.back() == refused(std::format("W{}", KEPT), lobby::Refusal::WRONG_GAME_ID));
    CHECK(lobby.host.take_refused().empty());
}

TEST_CASE("which joins must name the host's game", "[lobby][host]") {
    SECTION("from logic version 160 always") {
        Lobby lobby;
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join("Worm", 160, ""));
        CHECK(lobby.to(slot).front() == lobby::bare(Opcode::WRONG_GAME_ID));
    }

    SECTION("before 160 only a join that names one") {
        Lobby lobby;
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join("Worm", 159, "4321"));
        CHECK(lobby.to(slot).front() == lobby::bare(Opcode::WRONG_GAME_ID));
        lobby.from(slot, join("Worm", 159, ""));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
    }

    SECTION("on WormNET every join") {
        lobby::HostOptions options = host_options();
        options.wormnet = true;
        options.game_id = "4321";
        Lobby lobby(options);
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join("Worm", 159, ""));
        CHECK(lobby.to(slot).front() == lobby::bare(Opcode::WRONG_GAME_ID));
        lobby.from(slot, join("Worm", 159, "4321"));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
    }
}

TEST_CASE("joins the host closes", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    // Only a build too old is a player turned away: the rest are messages
    // the host doesn't take.
    std::optional<lobby::RefusedPlayer> turned_away;

    SECTION("a request too short") {
        Bytes message = join("Worm");
        message.resize(100);
        lobby.from(slot, message);
    }

    SECTION("a second request") {
        lobby.from(slot, join("Worm"));
        static_cast<void>(lobby.to(slot));
        lobby.from(slot, join("Worm"));
    }

    SECTION("a build older than 59") {
        const std::int32_t version = GENERATE(58, 1, 0);
        lobby.from(slot, join("Worm", version));
        CHECK(lobby.host.version_of(slot) == version);
        turned_away = refused("Worm", lobby::Refusal::TOO_OLD);
    }

    SECTION("a request with no version") {
        lobby::JoinBlock block{};
        block[0] = FIRST_VERSION_BASE - 1;
        lobby.from(slot, lobby::join_request("Worm", "extern", block));
        CHECK(lobby.host.version_of(slot) == -3);
        turned_away = refused("Worm", lobby::Refusal::TOO_OLD);
    }

    SECTION("an older build's 84 bytes, at any step") {
        Bytes old = join("Worm");
        old.resize(lobby::OLD_JOIN_SIZE);
        const bool first = GENERATE(true, false);
        if (!first) {
            lobby.from(slot, join("Worm"));
            static_cast<void>(lobby.to(slot));
        }

        lobby.from(slot, old);
        CHECK(lobby.host.version_of(slot) == -4);
        turned_away = refused("Worm", lobby::Refusal::TOO_OLD);
    }

    SECTION("an answer to a challenge never sent") { lobby.from(slot, lobby::bare(Opcode::CHALLENGE_ANSWER)); }

    SECTION("a message under 2 bytes, and what came after it") {
        Bytes stream = framed(Bytes{4});
        const Bytes after = framed(join("Worm"));
        stream.insert(stream.end(), after.begin(), after.end());
        lobby.host.received(slot, stream);
    }

    CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
    CHECK(lobby.to(slot).empty());
    CHECK(lobby.host.take_refused() ==
          (turned_away ? std::vector<lobby::RefusedPlayer>{*turned_away} : std::vector<lobby::RefusedPlayer>{}));

    // A closed slot takes nothing more; the pass frees it.
    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot).empty());
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.step(slot) == SlotStep::FREE);
    CHECK(lobby.host.accept(LOOPBACK) == slot);
}

TEST_CASE("pings in the join, and messages it leaves alone", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    // A ping as a message gets WRONG_PROTOCOL; a ping on the framing's own
    // channel a pong.
    lobby.from(slot, lobby::bare(Opcode::PING));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PROTOCOL)});
    lobby.host.received(slot, framing::frame(framing::Channel::PING, {}));
    CHECK(lobby.host.take_outgoing(slot) == framing::frame(framing::Channel::PONG, {}));

    // An empty message, an opcode the join does not know and a message too
    // long for the host are passed over.
    lobby.host.received(slot, framing::frame(framing::Channel::LOBBY, {}));
    lobby.from(slot, lobby::bare(Opcode::READY));
    lobby.from(slot, Bytes(lobby::MAX_MESSAGE_SIZE, 4));
    CHECK(lobby.to(slot).empty());
    CHECK(lobby.host.step(slot) == SlotStep::JOINING);
}

TEST_CASE("the password", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.password = "secret";
    Lobby lobby(options);
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    // An answer before the host asks closes the slot.
    SECTION("unasked") {
        lobby.from(slot, lobby::password_answer("secret"));
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
    }

    SECTION("asked") {
        lobby.from(slot, join("Worm"));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::PASSWORD_REQUIRED)});
        CHECK(lobby.host.step(slot) == SlotStep::PASSWORD);

        SECTION("wrong, or with no end, then right") {
            Bytes wrong = lobby::password_answer("secreT");

            if (GENERATE(false, true)) {
                std::fill_n(wrong.begin() + 2, 18, std::uint8_t{'p'});
            }

            lobby.from(slot, wrong);
            CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PASSWORD)});
            CHECK(lobby.host.step(slot) == SlotStep::JOINING);
            CHECK(lobby.host.take_refused() ==
                  std::vector<lobby::RefusedPlayer>{refused("Worm", lobby::Refusal::WRONG_PASSWORD)});
            lobby.from(slot, join("Worm"));
            static_cast<void>(lobby.to(slot));
            lobby.from(slot, lobby::password_answer("secret"));
            CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
            CHECK(lobby.host.step(slot) == SlotStep::ACCEPTED);
        }

        SECTION("too short") {
            Bytes answer = lobby::password_answer("secret");
            answer.resize(19);
            lobby.from(slot, answer);
            CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
        }
    }
}

TEST_CASE("the player info the host refuses", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.max_players = 3;
    Lobby lobby(options);
    const std::size_t slot = lobby.accepted("Worm");
    lobby::Refusal refusal = lobby::Refusal::PLAYER_NOT_VALID;

    SECTION("a nick other than the join's") { lobby.from(slot, player_info("Wurm")); }

    SECTION("a nick with no end") {
        Bytes info = player_info("Worm");
        std::fill_n(info.begin() + 2, 17, std::uint8_t{'x'});
        lobby.from(slot, info);
    }

    SECTION("a flag outside 1-50") {
        const std::uint8_t flag = GENERATE(std::uint8_t{0}, std::uint8_t{51}, std::uint8_t{0xFF});
        lobby.from(slot, player_info("Worm", CLIENT_BLOB, flag));
    }

    SECTION("a league text with no end") {
        Bytes info = player_info("Worm");
        std::fill_n(info.begin() + 69, 41, std::uint8_t{'z'});
        lobby.from(slot, info);
    }

    SECTION("a nick another join took first") {
        const std::size_t first = lobby.accepted("Worm");
        lobby.from(first, player_info("Worm"));
        REQUIRE(lobby.host.step(first) == SlotStep::LOBBY);
        lobby.from(slot, player_info("Worm"));
        refusal = lobby::Refusal::NICK_TAKEN;
    }

    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::NICK_REFUSED)});
    CHECK(lobby.host.step(slot) == SlotStep::JOINING);
    CHECK(lobby.host.row_of(slot) == -1);
    // The nick the join named, whatever the player info says.
    CHECK(lobby.host.take_refused() == std::vector<lobby::RefusedPlayer>{refused("Worm", refusal)});
}

TEST_CASE("the player info the host closes on", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    SECTION("before the accept") { lobby.from(slot, player_info("Worm")); }

    SECTION("too short") {
        lobby.from(slot, join("Worm"));
        Bytes info = player_info("Worm");
        info.resize(109);
        lobby.from(slot, info);
    }

    CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
}

TEST_CASE("a full game", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.max_players = 2;
    Lobby lobby(options);
    const std::size_t first = lobby.accepted("A");
    const std::size_t second = lobby.accepted("B");
    lobby.from(first, player_info("A"));
    lobby.clear();

    // The game filled while the second player was on its way in.
    lobby.from(second, player_info("B"));
    CHECK(lobby.to(second) == std::vector<Bytes>{lobby::bare(Opcode::GAME_FULL)});
    CHECK(lobby.host.step(second) == SlotStep::JOINING);

    const std::size_t third = lobby.host.accept(LOOPBACK).value();
    lobby.from(third, join("C"));
    CHECK(lobby.to(third) == std::vector<Bytes>{lobby::bare(Opcode::GAME_FULL)});
    CHECK(lobby.host.take_refused() == std::vector<lobby::RefusedPlayer>{refused("B", lobby::Refusal::GAME_FULL),
                                                                         refused("C", lobby::Refusal::GAME_FULL)});
}

TEST_CASE("a player turned away is named by their own join, not by the one before them in their slot",
          "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.max_players = 2;
    Lobby lobby(options);
    const std::size_t gone = lobby.accepted("Gone");
    static_cast<void>(lobby.joined("A"));
    lobby.host.connection_lost(gone);
    lobby.host.pass(ALL_SENT);
    REQUIRE(lobby.host.step(gone) == SlotStep::FREE);

    // The slot again, and the player info with no join first.
    REQUIRE(lobby.host.accept(LOOPBACK) == gone);
    lobby.from(gone, player_info("Next"));
    CHECK(lobby.to(gone) == std::vector<Bytes>{lobby::bare(Opcode::GAME_FULL)});
    CHECK(lobby.host.take_refused() == std::vector<lobby::RefusedPlayer>{refused("", lobby::Refusal::GAME_FULL)});
}

TEST_CASE("a full game asks no password", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.max_players = 2;
    options.password = "secret";
    Lobby lobby(options);
    const std::size_t asked = lobby.host.accept(LOOPBACK).value();
    lobby.from(asked, join("A"));
    static_cast<void>(lobby.to(asked));

    const std::size_t other = lobby.host.accept(LOOPBACK).value();
    lobby.from(other, join("B"));
    lobby.from(other, lobby::password_answer("secret"));
    lobby.from(other, player_info("B"));
    REQUIRE(lobby.host.step(other) == SlotStep::LOBBY);

    lobby.from(asked, lobby::password_answer("secret"));
    CHECK(lobby.to(asked) == std::vector<Bytes>{lobby::bare(Opcode::GAME_FULL)});
    CHECK(lobby.host.take_refused() == std::vector<lobby::RefusedPlayer>{refused("A", lobby::Refusal::GAME_FULL)});
}

TEST_CASE("six connections at most, and slots lost before they join", "[lobby][host]") {
    Lobby lobby;
    for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
        CHECK(lobby.host.accept(LOOPBACK) == slot);
    }

    CHECK_FALSE(lobby.host.accept(LOOPBACK).has_value());

    // A free slot can lose nothing; a lost one takes no bytes, and the pass
    // frees it.
    lobby.host.connection_lost(3);
    lobby.from(3, join("Worm"));
    CHECK(lobby.to(3).empty());
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.step(3) == SlotStep::FREE);
    lobby.host.connection_lost(3);
    CHECK(lobby.host.step(3) == SlotStep::FREE);
    lobby.from(3, join("Worm"));
    CHECK(lobby.to(3).empty());
    CHECK(lobby.host.accept(LOOPBACK) == 3);
    lobby.from(3, join("Worm"));
    CHECK(lobby.to(3) == std::vector<Bytes>{lobby::accepted(500)});
}

TEST_CASE("the scheme a joining player gets", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    const auto [builtin, modified] = GENERATE(std::pair{-1, false}, std::pair{-1, true}, std::pair{5, true});
    options.scheme.builtin = builtin;
    options.scheme.modified = modified;
    options.scheme.body.fill(FakeSchemes::DEFAULT_EXTENDED_BYTE);
    std::int32_t version = 500;
    lobby::VersionBlob blob = CLIENT_BLOB;
    std::size_t length = 304;

    SECTION("an extended option last changed") {
        const std::size_t option = GENERATE(std::size_t{3}, std::size_t{50}, std::size_t{109});
        options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + option) = 1;
        // Options 0-2 are not compared.
        options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + 2) = 1;
        length = 302 + option;
    }

    SECTION("no extended option changed") { options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET) = 1; }

    SECTION("a client before 483") {
        options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + 50) = 1;
        version = 482;
    }

    SECTION("a client whose extended options stop early") {
        const std::uint16_t tag0 = GENERATE(std::uint16_t{1026}, std::uint16_t{1049});
        blob = chained_blob(hex(std::format("02 00 {:02X} {:02X}", tag0 & 0xFF, tag0 >> 8)));
        length = 404;
    }

    SECTION("a client whose tag 0 is just outside them") {
        const std::uint16_t tag0 = GENERATE(std::uint16_t{1025}, std::uint16_t{1050});
        options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + 50) = 1;
        blob = chained_blob(hex(std::format("02 00 {:02X} {:02X}", tag0 & 0xFF, tag0 >> 8)));
        length = 352;
    }

    SECTION("a client whose tag 0 is the lowest 32-bit value: the difference wraps") {
        options.scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + 50) = 1;
        blob = chained_blob(hex("04 00 00 00 00 80"));
        length = 352;
    }

    Lobby lobby(options);
    const std::size_t slot = lobby.accepted("Worm", version);
    lobby.from(slot, player_info("Worm", blob));

    Bytes expected = lobby::scheme_message(builtin, modified ? 1 : 0, options.scheme.body);
    expected.resize(length);
    const auto sent = lobby.to(slot);
    REQUIRE(sent.size() == 3);
    CHECK(sent[1] == expected);
}

TEST_CASE("the map a joining player gets", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.map.named.reset();
    options.map.file = Bytes(100, 7);
    const Bytes fallback(30, 9);
    std::int32_t version = 500;
    std::vector<Bytes> map;

    SECTION("a file every version takes") {
        options.map.oldest_version = GENERATE(-1, -2);
        map = {lobby::map_file(options.map.file)};
    }

    SECTION("a file of its version") {
        options.map.oldest_version = 400;
        map = {lobby::map_file(options.map.file)};
        version = 400;
    }

    SECTION("a file of kind -4, from 322") {
        options.map.oldest_version = -4;
        map = {lobby::map_file(options.map.file)};
        version = 322;
    }

    SECTION("a file over 5120 bytes the player cannot take") {
        options.map.file.resize(6000);
        options.map.oldest_version = 400;
        options.map.fallback = fallback;
        map = {lobby::map_file(fallback)};
        version = 321;
    }

    SECTION("a file the player cannot take: the fallback, or nothing") {
        options.map.oldest_version = GENERATE(-4, 400);
        version = 321;

        if (GENERATE(true, false)) {
            options.map.fallback = fallback;
            map = {lobby::map_file(fallback)};
        }
    }

    Lobby lobby(options);
    const std::size_t slot = lobby.accepted("Worm", version);
    lobby.from(slot, player_info("Worm"));
    const auto sent = lobby.to(slot);
    REQUIRE(sent.size() >= 2);
    CHECK(std::vector<Bytes>(sent.begin() + 2, sent.end()) == map);
    CHECK_FALSE(lobby.host.map_pending(slot));
}

TEST_CASE("a map file in pieces", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.map.named.reset();
    options.map.file.resize(12000);

    for (std::size_t at = 0; at < options.map.file.size(); ++at) {
        options.map.file[at] = static_cast<std::uint8_t>(at);
    }

    const Bytes& file = options.map.file;
    Lobby lobby(options);
    const std::size_t slot = lobby.accepted("Worm");
    lobby.from(slot, player_info("Worm"));
    CHECK(lobby.to(slot).size() == 2);
    CHECK(lobby.host.map_pending(slot));
    const auto ready = lobby::ready_flag({.ready = 1, .row = 1});

    // Nothing goes on while the connection still has bytes to send.
    std::array<std::size_t, lobby::HOST_SLOTS> unsent{};
    unsent[slot] = 1;
    lobby.host.pass(unsent);
    CHECK(lobby.to(slot).empty());

    lobby.host.pass(ALL_SENT);
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::map_chunk(12000, 0, std::span(file).first(5120))});

    // The ready flag waits for the last piece.
    lobby.from(slot, ready);
    CHECK(lobby.to(slot).empty());
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 0);

    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::map_chunk(12000, 5120, std::span(file).subspan(5120, 5120))});
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::map_chunk(12000, 10240, std::span(file).subspan(10240))});
    CHECK_FALSE(lobby.host.map_pending(slot));
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(slot).empty());

    lobby.from(slot, ready);
    CHECK(lobby.to(slot) == std::vector<Bytes>{ready});
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);
}

TEST_CASE("before 121 the pieces start with a team's worm count", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.map.named.reset();
    options.map.file.resize(6000);
    Lobby lobby(options);

    SECTION("with a team in the lobby") {
        const std::size_t first = lobby.joined("A");
        lobby.team(first, "Robaki");
        const std::size_t slot = lobby.accepted("Worm", 120);
        lobby.from(slot, player_info("Worm"));
        const auto sent = lobby.to(slot);
        REQUIRE(sent.size() == 4);
        CHECK(sent[3] == lobby::team_step(Opcode::TEAM_WORMS, {.slot = 0, .step = 0}));
    }

    SECTION("without one") {
        const std::size_t slot = lobby.accepted("Worm", 120);
        lobby.from(slot, player_info("Worm"));
        CHECK(lobby.to(slot).size() == 2);
    }

    SECTION("from 121") {
        const std::size_t first = lobby.joined("A");
        lobby.team(first, "Robaki");
        const std::size_t slot = lobby.accepted("Worm", 121);
        lobby.from(slot, player_info("Worm"));
        CHECK(lobby.to(slot).size() == 3);
    }
}

TEST_CASE("chat lines", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    const std::size_t c = lobby.joined("C");

    SECTION("to everyone, relayed to the others with the last byte zeroed") {
        Bytes line = lobby::chat("GLB:A:ALL:hello");
        line.back() = '!';
        lobby.from(a, line);
        line.back() = 0;
        CHECK(lobby.to(a).empty());
        CHECK(lobby.to(b) == std::vector<Bytes>{line});
        CHECK(lobby.to(c) == std::vector<Bytes>{line});
        REQUIRE(lobby.host.chat().size() == 1);
        CHECK(lobby.host.chat()[0].text == "hello");
    }

    SECTION("a SYS line to everyone that starts with the sender's nick") {
        lobby.from(a, lobby::chat("SYS:A:ALL:A waves"));
        CHECK(lobby.to(b) == std::vector<Bytes>{lobby::chat("SYS:A:ALL:A waves")});
        CHECK(lobby.host.chat().size() == 1);
    }

    SECTION("a private line to the host") {
        lobby.from(a, lobby::chat("PRV:A:Host:psst"));
        CHECK(lobby.to(b).empty());
        CHECK(lobby.host.chat().size() == 1);
    }

    SECTION("a private line to another player") {
        lobby.from(a, lobby::chat("PRV:A:B:psst"));
        CHECK(lobby.to(a).empty());
        CHECK(lobby.to(b) == std::vector<Bytes>{lobby::chat("PRV:A:B:psst")});
        CHECK(lobby.to(c).empty());
        CHECK(lobby.host.chat().empty());
    }

    SECTION("to everyone but a player whose connection is gone") {
        lobby.host.connection_lost(b);
        lobby.from(a, lobby::chat("GLB:A:ALL:hello"));
        CHECK(lobby.to(b).empty());
        CHECK(lobby.to(c) == std::vector<Bytes>{lobby::chat("GLB:A:ALL:hello")});
    }

    SECTION("lines that go nowhere") {
        const std::string line =
            GENERATE(std::string("GLB:A:B:hello"), std::string("SYS:A:ALL:hello"), std::string("SYS:A:ALL:Ab"),
                     std::string("SYS:A:B:A hello"), std::string("PRV:A:Nobody:psst"), std::string("XYZ:A:ALL:hello"),
                     std::string("GLB:B:ALL:not A's"), std::string("no colons"));
        lobby.from(a, lobby::chat(line));
        lobby.from(a, Bytes{0, 0});
        lobby.host.connection_lost(b);
        lobby.from(a, lobby::chat("PRV:A:B:to a player whose connection is gone"));
        CHECK(lobby.to(b).empty());
        CHECK(lobby.to(c).empty());
        CHECK(lobby.host.chat().empty());
    }
}

TEST_CASE("the host keeps the last 100 lines", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");

    for (int line = 0; line < 101; ++line) {
        lobby.from(slot, lobby::chat(std::format("GLB:A:ALL:{}", line)));
    }

    REQUIRE(lobby.host.chat().size() == 100);
    CHECK(lobby.host.chat().front().text == "1");
    CHECK(lobby.host.chat().back().text == "100");
}

TEST_CASE("a player's ready flag", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");

    Bytes ready = lobby::ready_flag({.ready = 1, .row = 1});
    ready[2] = 0x12;
    ready[3] = 0x34;
    lobby.from(a, ready);
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);
    const auto echo = lobby::ready_flag({.ready = 1, .row = 1});
    CHECK(lobby.to(a) == std::vector<Bytes>{echo});
    CHECK(lobby.to(b) == std::vector<Bytes>{echo});

    // Another's row, the host's, an empty row (its machine is 0, the first
    // slot's), a row past the table, or too short.
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 2}));
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 0}));
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 3}));
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 13}));
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = -1}));
    Bytes short_ready = lobby::ready_flag({.ready = 0, .row = 1});
    short_ready.resize(11);
    lobby.from(a, short_ready);
    CHECK(lobby.to(a).empty());
    CHECK(lobby.host.rows()[2][lobby::row::READY] == 0);
    CHECK(lobby.host.rows()[3][lobby::row::READY] == 0);
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);

    // Messages the lobby leaves alone.
    lobby.from(a, Bytes{15});
    lobby.from(a, lobby::bare(Opcode::START));
    CHECK(lobby.to(b).empty());
}

TEST_CASE("players' teams", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    const std::int32_t worms = GENERATE(0, -1, 5);
    options.team_worms = worms;
    Lobby lobby(options);
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.clear();

    Bytes added = lobby::team_added(1, team_data("Robaki", 0));
    added[2] = 0x55;
    lobby.from(a, added);
    added[2] = 0;
    CHECK(lobby.to(a) == std::vector<Bytes>{added});
    CHECK(lobby.to(b) == std::vector<Bytes>{added});
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 0);
    CHECK(lobby.host.team_count() == 1);
    const std::uint8_t worm_count = worms == 5 ? 5 : 3;
    REQUIRE(lobby.host.teams().size() == 1);
    CHECK(lobby.host.teams()[0].data == lobby::team_from_added(added, 0, worm_count));

    // The owner's second team takes its colour; another player's the first
    // one free.
    lobby.from(a, lobby::team_added(1, team_data("Second", 0)));
    lobby.from(b, lobby::team_added(2, team_data("Pirates", 0)));
    const auto teams = lobby.host.teams();
    REQUIRE(teams.size() == 3);
    CHECK(teams[1].data[lobby::team::COLOUR] == 0);
    CHECK(teams[2].data[lobby::team::COLOUR] == 1);
    lobby.clear();

    // A name in use, another's row, a broken message: nothing.
    lobby.from(b, lobby::team_added(2, team_data("Robaki", 0)));
    lobby.from(b, lobby::team_added(1, team_data("Other", 0)));
    Bytes broken = lobby::team_added(2, team_data("Other", 0));
    broken.resize(lobby::TEAM_ADDED_SIZE - 1);
    lobby.from(b, broken);
    CHECK(lobby.to(b).empty());
    CHECK(lobby.host.team_count() == 3);

    // Taken back: by its owner only, by a name in the lobby.
    lobby.from(b, lobby::take_back_team("Robaki"));
    lobby.from(a, lobby::take_back_team("Nobody's"));
    lobby.from(a, Bytes{16, 0, 0, 0});
    CHECK(lobby.to(a).empty());
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.clear();
    lobby.from(a, lobby::take_back_team("Robaki"));
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::take_back_team("Robaki")});
    CHECK(lobby.host.team_count() == 2);
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 0);
    // The row's team count, which nothing counted up, wraps.
    CHECK(lobby.host.rows()[1][lobby::row::TEAM_COUNT] == 0xFF);
}

TEST_CASE("a seventh team is refused", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");

    for (int team = 0; team < 6; ++team) {
        lobby.team(slot, std::format("Team {}", team));
    }

    lobby.from(slot, lobby::team_added(1, team_data("Seventh", 0)));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::TEAM_REFUSED)});
    CHECK(lobby.host.team_count() == 6);
}

TEST_CASE("the host's ready button", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");

    // No team, no ready.
    lobby.host.press_ready();
    CHECK(lobby.to(slot).empty());
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);

    lobby.team(slot, "Robaki");
    lobby.host.press_ready();
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = 0})});
    lobby.host.press_ready();
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = 0})});

    // A player joining a game of a built-in scheme takes it back, and tells
    // the others; one joining a scheme of the host's clears it quietly.
    lobby.host.press_ready();
    lobby.clear();
    const std::size_t joining = lobby.accepted("B");
    lobby.from(joining, player_info("B"));
    const auto told = lobby.to(slot);
    REQUIRE(told.size() == 2);
    CHECK(told[0] == lobby::ready_flag({.ready = 0, .row = 0}));
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby.to(joining).size() == 4);

    // A player leaving takes it back too.
    lobby.host.press_ready();
    lobby.clear();
    lobby.host.connection_lost(joining);
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::player_left(2), lobby::ready_flag({.ready = 0, .row = 0})});
}

TEST_CASE("the host's ready flag under a scheme of its own", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.scheme.modified = true;
    Lobby lobby(options);
    const std::size_t slot = lobby.joined("A");
    lobby.team(slot, "Robaki");
    lobby.host.press_ready();
    lobby.clear();

    const std::size_t joining = lobby.accepted("B");
    lobby.from(joining, player_info("B"));
    CHECK(lobby.to(slot).size() == 1);
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
}

TEST_CASE("a player leaving", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    lobby.team(a, "Robaki");
    lobby.team(b, "Pirates");
    lobby.team(a, "Second");
    lobby.from(b, lobby::ready_flag({.ready = 1, .row = 2}));
    lobby.clear();

    lobby.host.connection_lost(a);
    // Gone, but in until the pass.
    CHECK(lobby.host.player_count() == 3);
    lobby.from(a, lobby::chat("GLB:A:ALL:still here?"));
    CHECK(lobby.to(b).empty());

    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::player_left(1)});
    CHECK(lobby.host.step(a) == SlotStep::FREE);
    CHECK(lobby.host.row_of(a) == -1);
    CHECK(lobby.host.player_count() == 2);
    CHECK(lobby.host.rows()[1][lobby::row::PRESENT] == 0);
    CHECK(lobby.host.rows()[2][lobby::row::READY] == 0);
    REQUIRE(lobby.host.teams().size() == 1);
    CHECK(lobby::team_text(lobby.host.teams()[0].data, lobby::team::NAME) == "Pirates");
    CHECK(lobby.host.team_count() == 1);

    // The next player takes the slot and the row.
    CHECK(lobby.host.accept(LOOPBACK) == a);
    lobby.from(a, join("C"));
    lobby.from(a, player_info("C"));
    CHECK(lobby.host.row_of(a) == 1);
}

TEST_CASE("a lobby::Client joins the host", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.password = "secret";
    Lobby lobby(options);

    // The client and its slot, the bytes between them moved until both are
    // quiet.
    struct Player {
        lobby::Client client;
        std::size_t slot;
    };

    const auto join_client = [&lobby](std::string_view nick) {
        return Player{.client = lobby::Client({.nick = std::string(nick),
                                               .game_id = "extern",
                                               .password = "secret",
                                               .flag = 1,
                                               .version = {},
                                               .seed = 7},
                                              lobby.schemes, 0),
                      .slot = lobby.host.accept(LOOPBACK).value()};
    };
    std::vector<Player> players;
    players.reserve(2);
    players.push_back(join_client("Me"));
    const auto settle = [&lobby, &players] {
        for (int round = 0; round < 8; ++round) {
            for (Player& player : players) {
                const Bytes up = player.client.take_outgoing();
                lobby.host.received(player.slot, up);
            }

            lobby.host.pass(ALL_SENT);

            for (Player& player : players) {
                player.client.received(lobby.host.take_outgoing(player.slot), 1);
            }
        }
    };

    players[0].client.connected(0);
    settle();
    lobby::Client& me = players[0].client;
    REQUIRE(me.step() == lobby::Step::LOBBY);
    CHECK(me.own_row() == 1);
    CHECK(me.version() == 500);
    CHECK(me.player_count() == 2);
    CHECK(me.rows() == lobby.host.rows());
    CHECK(me.scheme_builtin() == 5);
    CHECK(me.map_ready());

    // Its team, its ready flag, the host's.
    lobby::StoredTeam stored{};
    stored[lobby::stored::IN_USE] = 1;
    put_text(stored, lobby::stored::NAME, "Robaki");
    REQUIRE(me.bring_team(0, stored));
    settle();
    REQUIRE(me.teams().size() == 1);
    CHECK(lobby::team_text(me.teams()[0].data, lobby::team::NAME) == "Robaki");
    CHECK(me.teams()[0].data[lobby::team::OWNER] == me.own_row());
    CHECK(lobby.host.team_count() == 1);
    REQUIRE(me.press_ready());
    settle();
    CHECK(me.own_ready());
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);
    lobby.host.press_ready();
    settle();
    CHECK(me.rows()[0][lobby::row::READY] == 1);

    // A second player comes in: every ready flag goes.
    players.push_back(join_client("You"));
    players[1].client.connected(0);
    settle();
    lobby::Client& you = players[1].client;
    REQUIRE(you.step() == lobby::Step::LOBBY);
    CHECK(you.own_row() == 2);
    CHECK(you.teams().size() == 1);
    CHECK(me.player_count() == 3);
    CHECK_FALSE(me.own_ready());
    CHECK(me.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby::row_text(you.rows()[1], lobby::row::NICK) == "Me");

    // And leaves.
    you.leave();
    lobby.host.connection_lost(players[1].slot);
    players.pop_back();
    settle();
    CHECK(me.player_count() == 2);
    CHECK(me.rows()[2][lobby::row::PRESENT] == 0);
}

// ---- The host's own changes and the start (H3) -----------------------------

namespace {

lobby::StoredTeam stored_team(std::string_view name, std::uint8_t cpu_level = 0) {
    lobby::StoredTeam stored{};
    stored[lobby::stored::IN_USE] = 1;
    put_text(stored, lobby::stored::NAME, name);
    put_text(stored, lobby::stored::WORM_NAMES, "Boggy");
    stored[lobby::stored::CPU_LEVEL] = cpu_level;
    stored[lobby::stored::GRAVE] = 3;
    stored[lobby::stored::TEAM_WEAPON] = 0xF0;
    stored.at(lobby::stored::FLAG_PIXELS) = 0x42;
    return stored;
}

// Every player in the lobby and the host ready.
void all_ready(Lobby& lobby) {
    for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
        if (lobby.host.step(slot) == SlotStep::LOBBY) {
            lobby.from(slot, lobby::ready_flag({.ready = 1, .row = lobby.host.row_of(slot)}));
        }
    }

    lobby.host.press_ready();
    lobby.clear();
}

bool any_ready(const lobby::Host& host) {
    return std::ranges::any_of(host.rows(), [](const lobby::PlayerRow& row) { return row[lobby::row::READY] != 0; });
}

}  // namespace

TEST_CASE("the host brings its own teams", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    const std::int32_t worms = GENERATE(0, 6);
    options.team_worms = worms;
    Lobby lobby(options);
    const std::size_t a = lobby.joined("A");
    lobby.team(a, "Pirates");
    all_ready(lobby);

    const lobby::StoredTeam robaki = stored_team("Robaki");
    REQUIRE(lobby.host.bring_team(3, robaki));
    const Bytes added = lobby::bring_team(0, 3, robaki);
    CHECK(lobby.to(a) == std::vector<Bytes>{added});
    CHECK_FALSE(any_ready(lobby.host));
    CHECK(lobby.host.team_count() == 2);
    const auto teams = lobby.host.teams();
    REQUIRE(teams.size() == 2);
    CHECK(teams[1].slot == 1);
    const std::uint8_t worm_count = worms == 0 ? 3 : 6;
    CHECK(teams[1].data == lobby::team_from_added(added, 1, worm_count));
    CHECK(teams[1].data[lobby::team::OWNER] == 0);
    CHECK(teams[1].data[0x123] == 3);
    CHECK(teams[1].data[0x125] == 0xF0);
    CHECK(teams[1].data[0x126] == 3);
    // Nothing counts the host's teams on its row.
    CHECK(lobby.host.rows()[0][lobby::row::TEAM_COUNT] == 0);

    // The host's second team takes the first one's colour.
    REQUIRE(lobby.host.bring_team(4, stored_team("Second")));
    CHECK(lobby.host.teams()[2].data[lobby::team::COLOUR] == 1);
    lobby.clear();

    // Refused: a name in the lobby, a computer team, no free team slot.
    all_ready(lobby);
    CHECK_FALSE(lobby.host.bring_team(5, stored_team("Pirates")));
    CHECK_FALSE(lobby.host.bring_team(5, stored_team("Computer", 2)));
    CHECK(lobby.to(a).empty());
    CHECK(any_ready(lobby.host));
    REQUIRE(lobby.host.bring_team(5, stored_team("Fourth")));
    REQUIRE(lobby.host.bring_team(6, stored_team("Fifth")));
    REQUIRE(lobby.host.bring_team(7, stored_team("Sixth")));
    lobby.clear();
    CHECK_FALSE(lobby.host.bring_team(8, stored_team("Seventh")));
    CHECK(lobby.to(a).empty());
    CHECK(lobby.host.team_count() == 6);
}

TEST_CASE("the host takes out any team", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    lobby.team(a, "Pirates");
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    all_ready(lobby);

    REQUIRE(lobby.host.take_out_team(0));
    const auto taken = std::vector<Bytes>{lobby::take_back_team("Pirates")};
    CHECK(lobby.to(a) == taken);
    CHECK(lobby.to(b) == taken);
    CHECK_FALSE(any_ready(lobby.host));
    REQUIRE(lobby.host.teams().size() == 1);
    CHECK(lobby::team_text(lobby.host.teams()[0].data, lobby::team::NAME) == "Robaki");
    // The owner's row counts one team less, a byte nothing counted up.
    CHECK(lobby.host.rows()[1][lobby::row::TEAM_COUNT] == 0xFF);

    REQUIRE(lobby.host.take_out_team(1));
    CHECK(lobby.host.rows()[0][lobby::row::TEAM_COUNT] == 0xFF);
    CHECK(lobby.host.team_count() == 0);
    lobby.clear();

    // A free team slot, or none at all.
    CHECK_FALSE(lobby.host.take_out_team(0));
    CHECK_FALSE(lobby.host.take_out_team(lobby::TEAM_SLOTS));
    CHECK(lobby.to(a).empty());
}

TEST_CASE("the host sends a player away", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    lobby.team(a, "Pirates");
    all_ready(lobby);

    // The host's row, past the rows: nothing at all.
    lobby.host.kick(0);
    lobby.host.kick(lobby::PLAYER_ROWS);
    CHECK(any_ready(lobby.host));

    // A row that is not in: the ready flags only.
    lobby.host.kick(5);
    CHECK_FALSE(any_ready(lobby.host));
    CHECK(lobby.to(a).empty());

    lobby.host.kick(1);
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::bare(Opcode::GAME_CLOSED)});
    CHECK(lobby.to(b).empty());
    CHECK(lobby.host.step(a) == SlotStep::CLOSED);
    // In until the pass, which takes the player and its teams out.
    CHECK(lobby.host.player_count() == 3);
    CHECK(lobby.host.lost_rows() == std::vector<std::size_t>{1});
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::player_left(1)});
    CHECK(lobby.host.step(a) == SlotStep::FREE);
    CHECK(lobby.host.lost_rows().empty());
    CHECK(lobby.host.player_count() == 2);
    CHECK(lobby.host.team_count() == 0);
}

TEST_CASE("a team's colour, handicap and worms", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.team_worms = 4;
    Lobby lobby(options);
    const std::size_t a = lobby.joined("A");
    lobby.team(a, "Pirates");
    const auto team = [&lobby] { return lobby.host.teams()[0].data; };
    const auto step_message = [](Opcode which, std::int32_t step) {
        return std::vector<Bytes>{lobby::team_step(which, {.slot = 0, .step = step})};
    };

    SECTION("the colour") {
        const auto colour = [&team] { return team()[lobby::team::COLOUR]; };
        all_ready(lobby);
        lobby.host.step_colour(0, 1, false);
        CHECK(colour() == 1);
        CHECK(lobby.to(a) == step_message(Opcode::TEAM_COLOUR, 1));
        CHECK_FALSE(any_ready(lobby.host));

        // At either end a step past it does nothing, unless it goes round.
        for (int step = 0; step < 4; ++step) {
            lobby.host.step_colour(0, 1, false);
        }

        lobby.clear();
        all_ready(lobby);
        lobby.host.step_colour(0, 1, false);
        CHECK(colour() == 5);
        CHECK(lobby.to(a).empty());
        CHECK(any_ready(lobby.host));
        lobby.host.step_colour(0, 1, true);
        CHECK(colour() == 0);
        lobby.host.step_colour(0, -1, false);
        lobby.host.step_colour(0, 0, false);
        CHECK(colour() == 0);
        lobby.host.step_colour(0, -1, true);
        CHECK(colour() == 5);
        lobby.host.step_colour(0, 0, false);
        CHECK(colour() == 5);
        CHECK(lobby.to(a) == std::vector<Bytes>{lobby::team_step(Opcode::TEAM_COLOUR, {.slot = 0, .step = 1}),
                                                lobby::team_step(Opcode::TEAM_COLOUR, {.slot = 0, .step = -1}),
                                                lobby::team_step(Opcode::TEAM_COLOUR, {.slot = 0, .step = 0})});
    }

    SECTION("the handicap") {
        const auto handicap = [&team] { return static_cast<std::int8_t>(team()[lobby::team::HANDICAP]); };
        all_ready(lobby);
        lobby.host.step_handicap(0, 1, false);
        CHECK(handicap() == 1);
        CHECK(lobby.to(a) == step_message(Opcode::TEAM_HANDICAP, 1));
        CHECK_FALSE(any_ready(lobby.host));

        lobby.host.step_handicap(0, 1, false);
        CHECK(lobby.to(a).empty());
        lobby.host.step_handicap(0, 1, true);
        CHECK(handicap() == -1);
        lobby.host.step_handicap(0, -1, false);
        CHECK(handicap() == -1);
        lobby.host.step_handicap(0, -1, true);
        CHECK(handicap() == 1);
        lobby.host.step_handicap(0, -1, false);
        CHECK(handicap() == 0);
        CHECK(lobby.to(a).size() == 3);
    }

    SECTION("the worms") {
        const auto worms = [&team] { return team()[lobby::team::WORMS]; };
        all_ready(lobby);
        lobby.host.step_worms(0, 1);
        CHECK(worms() == 5);
        CHECK(lobby.to(a) == step_message(Opcode::TEAM_WORMS, 1));
        CHECK_FALSE(any_ready(lobby.host));

        lobby.host.step_worms(0, 4);
        CHECK(worms() == 5);
        lobby.host.step_worms(0, -5);
        CHECK(worms() == 5);
        lobby.host.step_worms(0, 3);
        CHECK(worms() == 8);
        lobby.host.step_worms(0, -7);
        CHECK(worms() == 1);
        lobby.clear();
    }

    SECTION("48 worms in the lobby at most") {
        // The players' teams take what the host says, checked or not.
        lobby::HostOptions many = host_options();
        many.team_worms = 21;
        Lobby full(many);
        const std::size_t slot = full.joined("A");
        full.team(slot, "Pirates");
        full.team(slot, "Second");
        REQUIRE(full.host.bring_team(0, stored_team("Robaki")));
        full.clear();
        const auto worms = [&full] { return full.host.teams()[2].data[lobby::team::WORMS]; };
        // 7 worms, but 49 in the lobby.
        full.host.step_worms(2, -14);
        CHECK(worms() == 21);
        full.host.step_worms(2, -20);
        CHECK(worms() == 1);
        full.host.step_worms(2, 5);
        CHECK(worms() == 6);
        full.host.step_worms(2, 1);
        CHECK(worms() == 6);
        CHECK(full.to(slot).size() == 2);
    }

    SECTION("a free team slot") {
        lobby.host.step_colour(1, 1, true);
        lobby.host.step_handicap(1, 1, true);
        lobby.host.step_worms(1, 1);
        lobby.host.step_colour(lobby::TEAM_SLOTS, 1, true);
        CHECK(lobby.to(a).empty());
        CHECK(lobby.host.team_count() == 1);
    }
}

TEST_CASE("the host changes an option", "[lobby][host]") {
    const auto [which, offset] = GENERATE(
        std::pair{Opcode::ROUND_TIME, std::size_t{0x17}}, std::pair{Opcode::TURN_TIME, std::size_t{0x16}},
        std::pair{Opcode::NUMBER_OF_WINS, std::size_t{0x18}}, std::pair{Opcode::WORM_SELECT, std::size_t{0x09}},
        std::pair{Opcode::WORM_ENERGY, std::size_t{0x15}}, std::pair{Opcode::WORM_PLACEMENT, std::size_t{0x14}});
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    lobby.team(a, "Pirates");
    all_ready(lobby);

    REQUIRE(lobby.host.set_option(which, 0xF2, 400));
    CHECK(lobby.host.scheme().body.at(offset) == 0xF2);
    CHECK(lobby.host.scheme().modified);
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::host_option(which, 0xF2)});
    CHECK_FALSE(any_ready(lobby.host));
    // Worm select and the number of wins take the scheme's oldest version
    // again.
    const bool takes_oldest = which == Opcode::WORM_SELECT || which == Opcode::NUMBER_OF_WINS;
    CHECK(lobby.host.scheme().oldest_version == (takes_oldest ? 400 : -7));
    REQUIRE(lobby.host.set_option(which, 0xF2));
    CHECK(lobby.host.scheme().oldest_version == (takes_oldest ? 400 : -7));
    lobby.clear();

    // A player who joins now gets the scheme as changed.
    const std::size_t b = lobby.accepted("B");
    lobby.from(b, player_info("B"));
    const auto sent = lobby.to(b);
    REQUIRE(sent.size() == 4);
    CHECK(lobby::opcode_of(sent[2]) == Opcode::SCHEME);
}

TEST_CASE("options the host does not change", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.scheme_locked = true;
    Lobby locked(options);
    const std::size_t a = locked.joined("A");
    CHECK_FALSE(locked.host.set_option(Opcode::ROUND_TIME, 1));
    CHECK_FALSE(locked.host.set_scheme({.builtin = 2, .modified = false, .body = {}, .oldest_version = -7}));
    CHECK(locked.to(a).empty());
    CHECK(locked.host.scheme().builtin == 5);

    Lobby lobby;
    CHECK_FALSE(lobby.host.set_option(Opcode::TEAM_COLOUR, 1));
    CHECK_FALSE(lobby.host.scheme().modified);
}

TEST_CASE("the host chooses a scheme", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A", 482);
    const std::size_t b = lobby.joined("B");
    lobby.team(a, "Pirates");
    all_ready(lobby);

    SECTION("a built-in as it loads") {
        REQUIRE(lobby.host.set_scheme({.builtin = 3, .modified = false, .body = {}, .oldest_version = -7}));
        CHECK(lobby.to(a) == std::vector<Bytes>{lobby::builtin_scheme(3)});
        CHECK(lobby.to(b) == std::vector<Bytes>{lobby::builtin_scheme(3)});
    }

    SECTION("a built-in changed") {
        const lobby::HostedScheme scheme{.builtin = 3, .modified = true, .body = {}, .oldest_version = -7};
        REQUIRE(lobby.host.set_scheme(scheme));
        Bytes expected = lobby::scheme_message(3, 1, scheme.body);
        expected.resize(304);
        CHECK(lobby.to(a) == std::vector<Bytes>{expected});
    }

    SECTION("a scheme file, at each player's length") {
        lobby::HostedScheme scheme{.builtin = -1, .modified = false, .body = {}, .oldest_version = 300};
        scheme.body.fill(FakeSchemes::DEFAULT_EXTENDED_BYTE);
        scheme.body.at(lobby::SCHEME_EXTENDED_OFFSET + 40) = 1;
        REQUIRE(lobby.host.set_scheme(scheme));
        Bytes old = lobby::scheme_message(-1, 0, scheme.body);
        old.resize(304);
        Bytes current = lobby::scheme_message(-1, 0, scheme.body);
        current.resize(342);
        CHECK(lobby.to(a) == std::vector<Bytes>{old});
        CHECK(lobby.to(b) == std::vector<Bytes>{current});
        CHECK(lobby.host.scheme().oldest_version == 300);
    }

    CHECK_FALSE(any_ready(lobby.host));
}

TEST_CASE("the host chooses a map", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");
    lobby.team(a, "Pirates");
    all_ready(lobby);

    lobby::HostedMap file;
    file.file = Bytes(6000, 4);
    lobby.host.set_map(file);
    CHECK(lobby.to(a).empty());
    CHECK(lobby.host.map_pending(a));
    CHECK(lobby.host.map_pending(b));
    CHECK_FALSE(any_ready(lobby.host));
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::map_chunk(6000, 0, std::span(lobby.host.map().file).first(5120))});

    // A map of the library: the pieces go on, from the file they started
    // with.
    lobby::HostedMap named;
    named.named = map_name("Island");
    lobby.host.set_map(named);
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::map_chunk(6000, 0, std::span(file.file).first(5120)),
                                            lobby::map_descriptor(map_name("Island"))});
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::map_descriptor(map_name("Island"))});
    CHECK(lobby.host.map_pending(a));
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::map_chunk(6000, 5120, std::span(file.file).subspan(5120))});
    CHECK_FALSE(lobby.host.map_pending(a));
}

TEST_CASE("a slot's next piece outlives its player", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.map.named.reset();
    options.map.file = Bytes(12000, 1);
    Lobby lobby(options);
    const std::size_t a = lobby.joined("A");
    lobby.host.pass(ALL_SENT);
    lobby.clear();
    lobby.host.pass(ALL_SENT);
    const std::size_t b = lobby.joined("B");
    lobby.host.connection_lost(a);
    lobby.host.pass(ALL_SENT);
    lobby::HostedMap smaller;
    smaller.file = Bytes(6000, 2);
    lobby.host.set_map(smaller);
    lobby::HostedMap named;
    named.named = map_name("Island");
    lobby.host.set_map(named);
    lobby.clear();

    // The slot's next piece is past the file the pieces come from now: none.
    const std::size_t c = lobby.accepted("C");
    REQUIRE(c == a);
    lobby.from(c, player_info("C"));
    CHECK(lobby.host.map_pending(c));
    lobby.clear();
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(c).empty());
    CHECK_FALSE(lobby.host.map_pending(c));
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::map_chunk(6000, 0, std::span(smaller.file).first(5120))});
}

TEST_CASE("the host's chat lines", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B");

    lobby.host.say("GLB:Host:ALL:hello");
    CHECK(lobby.to(a) == std::vector<Bytes>{lobby::chat("GLB:Host:ALL:hello")});
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::chat("GLB:Host:ALL:hello")});
    REQUIRE(lobby.host.chat().size() == 1);
    CHECK(lobby.host.chat().back().text == "hello");

    lobby.host.say_to(2, "PRV:Host:B:psst");
    CHECK(lobby.to(a).empty());
    CHECK(lobby.to(b) == std::vector<Bytes>{lobby::chat("PRV:Host:B:psst")});
    CHECK(lobby.host.chat().size() == 1);

    // The host's own row, a row that is not in, past the rows: nobody.
    lobby.host.say_to(0, "PRV:Host:Host:me");
    lobby.host.say_to(4, "PRV:Host:C:you");
    lobby.host.say_to(lobby::PLAYER_ROWS, "PRV:Host:D:you");
    CHECK(lobby.to(a).empty());
    CHECK(lobby.to(b).empty());
}

TEST_CASE("when the host may start", "[lobby][host]") {
    Lobby lobby;

    // No team: never.
    CHECK(lobby.host.start_plan().readiness == Readiness::CANNOT_START);
    CHECK_FALSE(lobby.host.start_plan().can_start());

    // Alone with a team, ready or not.
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    CHECK(lobby.host.start_plan().readiness == Readiness::HOST_ALONE_UNREADY);
    CHECK(lobby.host.start_plan().can_start());
    lobby.host.press_ready();
    CHECK(lobby.host.start_plan().readiness == Readiness::EVERYONE_READY);

    // A player who is not ready, the host who is not ready.
    const std::size_t a = lobby.joined("A");
    CHECK(lobby.host.start_plan().readiness == Readiness::CANNOT_START);
    lobby.from(a, lobby::ready_flag({.ready = 1, .row = 1}));
    CHECK(lobby.host.start_plan().readiness == Readiness::CANNOT_START);
    lobby.host.press_ready();
    const lobby::StartPlan plan = lobby.host.start_plan();
    CHECK(plan.readiness == Readiness::EVERYONE_READY);
    CHECK(plan.can_start());
    CHECK(plan.logic_version == 500);
    CHECK(plan.blocked.empty());
    CHECK_FALSE(plan.version_conflict);
}

TEST_CASE("the logic version the game plays", "[lobby][host]") {
    const auto [versions, played] = GENERATE(table<std::vector<std::int32_t>, std::int32_t>({
        {{500}, 500},
        {{500, 119}, 114},
        {{305}, 294},
        {{310, 400}, 308},
        {{300}, 300},
        {{82}, 82},
        {{80, 500}, 80},
        {{70, 60}, 60},
    }));
    Lobby lobby;

    for (std::size_t player = 0; player < versions.size(); ++player) {
        static_cast<void>(lobby.joined(std::format("P{}", player), versions[player]));
    }

    const lobby::StartPlan plan = lobby.host.start_plan();
    CHECK(plan.logic_version == played);
    CHECK_FALSE(plan.version_conflict);
}

TEST_CASE("the laser sight and 3.6.28", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    std::int32_t version = 82;
    std::int32_t played = 79;

    SECTION("its ammunition") { options.scheme.body[0xC8] = 1; }

    SECTION("utility crates") { options.scheme.body[0x10] = 1; }

    SECTION("utility crates read as a signed byte") {
        options.scheme.body[0x10] = 0x80;
        played = 82;
    }

    SECTION("a version outside 80-83") {
        options.scheme.body[0xC8] = 1;
        version = GENERATE(79, 84);
        played = version;
    }

    Lobby lobby(options);
    static_cast<void>(lobby.joined("A", version));
    CHECK(lobby.host.start_plan().logic_version == played);
}

TEST_CASE("players the game cannot start with", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.scheme.body[0xC8] = 1;

    SECTION("3.6.28.22 with an older player") {
        Lobby lobby(options);
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        static_cast<void>(lobby.joined("A", 80));
        static_cast<void>(lobby.joined("B", 70));
        all_ready(lobby);
        const lobby::StartPlan plan = lobby.host.start_plan();
        CHECK(plan.version_conflict);
        CHECK(plan.logic_version == 70);
        CHECK(plan.blocked.empty());
        CHECK(plan.readiness == Readiness::EVERYONE_READY);
        CHECK_FALSE(plan.can_start());
        CHECK_FALSE(lobby.host.start(1));
    }

    SECTION("a map or a scheme too new") {
        const auto [map_oldest, scheme_oldest, map, scheme] = GENERATE(table<std::int32_t, std::int32_t, bool, bool>({
            {400, -7, true, false},
            {-2, -4, false, true},
            {-4, 400, true, true},
        }));
        options.map.oldest_version = map_oldest;
        options.scheme.oldest_version = scheme_oldest;
        Lobby lobby(options);
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        static_cast<void>(lobby.joined("A", 500));
        static_cast<void>(lobby.joined("B", 300));
        all_ready(lobby);
        const lobby::StartPlan plan = lobby.host.start_plan();
        REQUIRE(plan.blocked.size() == 1);
        CHECK(plan.blocked[0].row == 2);
        CHECK(plan.blocked[0].map == map);
        CHECK(plan.blocked[0].scheme == scheme);
        CHECK_FALSE(plan.can_start());
        CHECK_FALSE(lobby.host.start(1));
    }
}

TEST_CASE("the start", "[lobby][host]") {
    Lobby lobby;
    const std::size_t a = lobby.joined("A");
    const std::size_t b = lobby.joined("B", 300);
    const std::size_t joining = lobby.accepted("C");
    const std::size_t asked = lobby.host.accept(LOOPBACK).value();
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.clear();

    // Not while a player is not ready.
    CHECK_FALSE(lobby.host.start(0x1234));
    CHECK(lobby.to(a).empty());
    all_ready(lobby);

    CHECK(lobby.host.logic_version() == 0);
    REQUIRE(lobby.host.start(0x1234));
    CHECK(lobby.host.started());
    CHECK(lobby.host.logic_version() == 300);
    const auto start = std::vector<Bytes>{lobby::start_game({.seed = 0x1234, .logic_version = 300})};
    CHECK(lobby.to(a) == start);
    CHECK(lobby.to(b) == start);
    CHECK(lobby.to(joining).empty());
    CHECK(lobby.host.step(joining) == SlotStep::CLOSED);
    CHECK(lobby.host.step(asked) == SlotStep::CLOSED);
    CHECK(lobby.host.step(a) == SlotStep::LOBBY);

    // The lobby takes nothing more.
    CHECK_FALSE(lobby.host.start(0x1234));
    lobby.from(a, lobby::chat("GLB:A:ALL:hi"));
    lobby.host.connection_lost(b);
    lobby.host.pass(ALL_SENT);
    lobby.host.press_ready();
    CHECK_FALSE(lobby.host.bring_team(1, stored_team("Second")));
    CHECK_FALSE(lobby.host.take_out_team(0));
    lobby.host.kick(1);
    lobby.host.step_colour(0, 1, true);
    lobby.host.step_handicap(0, 1, true);
    lobby.host.step_worms(0, 1);
    CHECK_FALSE(lobby.host.set_option(Opcode::ROUND_TIME, 1));
    CHECK_FALSE(lobby.host.set_scheme({}));
    lobby.host.set_map({});
    lobby.host.say("GLB:Host:ALL:hi");
    lobby.host.say_to(1, "PRV:Host:A:hi");
    CHECK(lobby.to(a).empty());
    CHECK(lobby.to(b).empty());
    CHECK(lobby.host.step(b) == SlotStep::LOBBY);
    CHECK(lobby.host.player_count() == 3);
    CHECK(lobby.host.team_count() == 1);

    // The stream goes to the round's session as it stands.
    framing::Receiver stream = lobby.host.hand_over(a);
    stream.push(framed(lobby::bare(Opcode::PING)));
    CHECK(stream.receive(lobby::MAX_MESSAGE_SIZE).value() == lobby::bare(Opcode::PING));
}

TEST_CASE("the start sends older players the scheme again", "[lobby][host]") {
    // Stockpiling past 2 counts only with a number of wins (scheme byte 0x18).
    struct Case {
        std::size_t offset;
        std::uint8_t value;
        std::uint8_t wins;
        bool again;
    };

    const auto [offset, value, wins, again] = GENERATE(values<Case>({
        {0x06, 2, 1, true}, {0x06, 1, 1, false}, {0x08, 3, 1, true},  {0x08, 3, 0, false}, {0x08, 2, 1, false},
        {0x0D, 2, 1, true}, {0x0A, 4, 1, true},  {0x0B, 4, 1, true},  {0x11, 2, 1, false}, {0x11, 3, 1, true},
        {0x11, 4, 1, true}, {0x11, 5, 1, false}, {0x11, 6, 1, true},  {0x11, 7, 1, true},  {0x11, 8, 1, false},
        {0x13, 2, 1, true}, {0x12, 5, 1, true},  {0x12, 4, 1, false}, {0x05, 2, 1, true},  {0x05, 1, 1, false},
    }));
    lobby::HostOptions options = host_options();
    options.scheme.body[0x18] = wins;
    options.scheme.body.at(offset) = value;

    Lobby lobby(options);
    const std::size_t old = lobby.joined("Old", 100);
    const std::size_t current = lobby.joined("New");
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    all_ready(lobby);
    REQUIRE(lobby.host.start(5));

    const Bytes start = lobby::start_game({.seed = 5, .logic_version = 100});
    CHECK(lobby.to(current) == std::vector<Bytes>{start});
    Bytes scheme = lobby::scheme_message(5, 0, options.scheme.body);
    scheme.resize(304);
    const auto expected = again ? std::vector<Bytes>{scheme, lobby::ready_flag({.ready = 1, .row = 1}), start}
                                : std::vector<Bytes>{start};
    CHECK(lobby.to(old) == expected);
}

TEST_CASE("the start closes a join waiting for its password", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.password = "pw";
    Lobby lobby(options);
    const std::size_t asking = lobby.host.accept(LOOPBACK).value();
    lobby.from(asking, join("A"));
    REQUIRE(lobby.host.step(asking) == SlotStep::PASSWORD);
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    REQUIRE(lobby.host.start(5));
    CHECK(lobby.host.step(asking) == SlotStep::CLOSED);
}

TEST_CASE("from 121 the start sends no scheme again", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.scheme.body[0x06] = 2;
    Lobby lobby(options);
    const std::size_t player = lobby.joined("A", 121);
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    all_ready(lobby);
    REQUIRE(lobby.host.start(5));
    CHECK(lobby.to(player) == std::vector<Bytes>{lobby::start_game({.seed = 5, .logic_version = 121})});
}

// ---- After the round (H4) ---------------------------------------------------

namespace {

using lobby::HostStage;
using lobby::RoundEnd;

// Players A and B (rows 1 and 2) with a team each, the host with one, all
// ready and the match started at logic version `version`.
struct Match {
    explicit Match(std::int32_t b_version = 500, lobby::HostOptions options = host_options(), bool joining = false)
        : lobby(std::move(options)) {
        a = lobby.joined("A");
        b = lobby.joined("B", b_version);
        lobby.team(a, "Alpha");
        lobby.team(b, "Beta");
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        all_ready(lobby);

        if (joining) {
            c = lobby.accepted("C");
        }

        REQUIRE(lobby.host.start(0x1234));
        lobby.clear();
    }

    // The round played: every lobby slot's stream given back.
    void played(RoundEnd end, std::int32_t winner = -1, bool counted = false) {
        for (std::size_t slot = 0; slot < lobby::HOST_SLOTS; ++slot) {
            lobby.host.take_back(slot, lobby.host.hand_over(slot));
        }

        lobby.host.round_played({.end = end, .winner_alliance = winner, .counted = counted});
    }

    // Both players back from the round.
    void back() {
        lobby.from(a, lobby::word_message(Opcode::RETURNED, 1));
        lobby.from(b, lobby::word_message(Opcode::RETURNED, 2));
        lobby.clear();
    }

    Lobby lobby;
    std::size_t a = 0;
    std::size_t b = 0;
    std::size_t c = 0;
};

lobby::ReturnedRows back_rows(std::initializer_list<std::size_t> rows) {
    lobby::ReturnedRows back{};

    for (const std::size_t row : rows) {
        back.at(row) = 1;
    }

    return back;
}

std::int32_t team_byte(const lobby::Host& host, std::string_view name, std::size_t offset) {
    for (const lobby::LobbyTeam& team : host.teams()) {
        if (lobby::team_text(team.data, lobby::team::NAME) == name) {
            return team.data.at(offset);
        }
    }

    return -1;
}

std::int32_t wins_of(const lobby::Host& host, std::string_view name) {
    return team_byte(host, name, lobby::team::WINS);
}

std::int32_t colour_of(const lobby::Host& host, std::string_view name) {
    return team_byte(host, name, lobby::team::COLOUR);
}

}  // namespace

TEST_CASE("an unfinished round closes every connection", "[lobby][host]") {
    Match match;
    match.played(RoundEnd::UNFINISHED);
    Lobby& lobby = match.lobby;
    CHECK(lobby.host.stage() == HostStage::ENDED);
    CHECK(lobby.host.step(match.a) == SlotStep::CLOSED);
    CHECK(lobby.host.step(match.b) == SlotStep::CLOSED);
    CHECK(lobby.host.step(5) == SlotStep::FREE);
    CHECK(lobby.host.row_of(match.a) == -1);
    CHECK_FALSE(lobby.host.calling_back());

    // Nothing more happens.
    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    lobby.host.pass(ALL_SENT);
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    lobby.host.end_game();
    CHECK_FALSE(lobby.host.return_call());
    CHECK_FALSE(lobby.host.accept(LOOPBACK));
    CHECK(lobby.to(match.a).empty());
    CHECK(lobby.host.stage() == HostStage::ENDED);
}

TEST_CASE("the end screen after a match's first round", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    const std::int32_t alpha_colour = colour_of(lobby.host, "Alpha");
    match.played(RoundEnd::NEXT_ROUND, alpha_colour, true);
    CHECK(lobby.host.stage() == HostStage::END_SCREEN);
    CHECK_FALSE(lobby.host.started());
    CHECK(wins_of(lobby.host, "Alpha") == 1);
    CHECK(lobby.host.calling_back());

    // Only the host is back, and every ready flag is cleared, after a first
    // round too. The players are told nothing of it.
    CHECK(lobby.host.rows()[0][lobby::row::LOADED] == 1);
    CHECK(lobby.host.rows()[1][lobby::row::LOADED] == 0);
    CHECK(lobby.host.rows()[2][lobby::row::LOADED] == 0);
    CHECK_FALSE(any_ready(lobby.host));
    CHECK(lobby.to(match.a).empty());
    CHECK_FALSE(lobby.host.everyone_back());
    CHECK_FALSE(lobby.host.start_next_round(1));
    CHECK_FALSE(lobby.host.can_go_back_to_lobby());
    CHECK_FALSE(lobby.host.accept(LOOPBACK));

    // The call back, every 2 s.
    REQUIRE(lobby.host.return_call());
    const auto call = std::vector<Bytes>{lobby::word_message(Opcode::RETURN_CALL, 0)};
    CHECK(lobby.to(match.a) == call);
    CHECK(lobby.to(match.b) == call);

    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    const auto one_back = std::vector<Bytes>{lobby::returned_rows(back_rows({0, 1}))};
    CHECK(lobby.to(match.a) == one_back);
    CHECK(lobby.to(match.b) == one_back);
    CHECK(lobby.host.calling_back());

    lobby.from(match.b, lobby::word_message(Opcode::RETURNED, 2));
    CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::returned_rows(back_rows({0, 1, 2}))});
    CHECK(lobby.host.everyone_back());
    CHECK_FALSE(lobby.host.calling_back());
    CHECK_FALSE(lobby.host.return_call());
    CHECK(lobby.to(match.a).size() == 1);

    // The next round, once everyone is ready again: the match's own logic
    // version.
    CHECK(lobby.host.can_go_back_to_lobby());
    CHECK_FALSE(lobby.host.start_next_round(0x55));
    lobby.from(match.a, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.from(match.b, lobby::ready_flag({.ready = 1, .row = 2}));
    lobby.host.press_ready();
    lobby.clear();
    REQUIRE(lobby.host.start_next_round(0x55));
    CHECK(lobby.host.started());
    const auto start = std::vector<Bytes>{lobby::start_game({.seed = 0x55, .logic_version = 500})};
    CHECK(lobby.to(match.a) == start);
    CHECK(lobby.to(match.b) == start);
    CHECK_FALSE(lobby.host.start_next_round(0x55));

    // After a later round too; an uncounted win counts nothing.
    match.played(RoundEnd::NEXT_ROUND, alpha_colour, false);
    CHECK(lobby.host.stage() == HostStage::END_SCREEN);
    CHECK_FALSE(any_ready(lobby.host));
    CHECK(wins_of(lobby.host, "Alpha") == 1);
    CHECK(wins_of(lobby.host, "Beta") == 0);
}

TEST_CASE("after a round the next starts once everyone is back and ready, the host too", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::NEXT_ROUND);
    REQUIRE_FALSE(any_ready(lobby.host));

    // The host's ready takes no press until everyone is back.
    CHECK_FALSE(lobby.host.can_press_ready());
    lobby.host.press_ready();
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby.to(match.a).empty());
    match.back();
    CHECK(lobby.host.everyone_back());
    CHECK_FALSE(lobby.host.can_start_next_round());
    CHECK_FALSE(lobby.host.start_next_round(0x66));
    CHECK(lobby.to(match.a).empty());

    // Each ready, as it comes, and the host's own press, which every player
    // is told of.
    CHECK(lobby.host.can_press_ready());
    lobby.host.press_ready();
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
    const auto host_ready = std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = 0})};
    CHECK(lobby.to(match.a) == host_ready);
    CHECK(lobby.to(match.b) == host_ready);
    CHECK_FALSE(lobby.host.can_start_next_round());
    lobby.from(match.a, lobby::ready_flag({.ready = 1, .row = 1}));
    CHECK_FALSE(lobby.host.can_start_next_round());
    lobby.from(match.b, lobby::ready_flag({.ready = 1, .row = 2}));
    CHECK(lobby.host.can_start_next_round());
    // A ready taken back holds the start again.
    lobby.from(match.a, lobby::ready_flag({.ready = 0, .row = 1}));
    CHECK_FALSE(lobby.host.can_start_next_round());
    CHECK_FALSE(lobby.host.start_next_round(0x66));
    lobby.from(match.a, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.host.press_ready();
    CHECK_FALSE(lobby.host.can_start_next_round());
    lobby.host.press_ready();
    lobby.clear();
    REQUIRE(lobby.host.start_next_round(0x66));
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::start_game({.seed = 0x66, .logic_version = 500})});

    // Once the match is over the ready button takes no press.
    match.played(RoundEnd::MATCH_OVER);
    CHECK(lobby.host.stage() == HostStage::MATCH_OVER);
    match.back();
    CHECK_FALSE(lobby.host.can_press_ready());
    CHECK_FALSE(lobby.host.can_start_next_round());
}

TEST_CASE("a host alone is back at once, and starts the next round ready or not", "[lobby][host]") {
    Lobby lobby;
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    REQUIRE(lobby.host.start(1));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK(lobby.host.calling_back());
    CHECK_FALSE(lobby.host.return_call());
    CHECK_FALSE(lobby.host.calling_back());
    // A round of one allied group needs one for the next.
    CHECK(lobby.host.next_round_shows());
    CHECK(lobby.host.start_next_round(2));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby.host.start_next_round(3));
}

TEST_CASE("the end screen hides the next round's start and the host's ready once one allied group is left",
          "[lobby][host]") {
    // Alpha, Beta and the host's Robaki: three colours, so three groups.
    Match match;
    Lobby& lobby = match.lobby;
    CHECK_FALSE(lobby.host.next_round_shows());
    match.played(RoundEnd::NEXT_ROUND);
    match.back();
    CHECK(lobby.host.next_round_shows());
    // Every ready flag went with the round.
    CHECK_FALSE(lobby.host.can_start_next_round());

    // B leaves with Beta: two groups are left, enough.
    lobby.host.connection_lost(match.b);
    lobby.host.pass(ALL_SENT);
    REQUIRE(lobby.host.team_count() == 2);
    CHECK(lobby.host.next_round_shows());
    lobby.from(match.a, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.host.press_ready();
    CHECK(lobby.host.can_start_next_round());

    // A leaves with Alpha: the host's group alone is fewer than the round
    // had, and neither button shows or takes a press.
    lobby.host.connection_lost(match.a);
    lobby.host.pass(ALL_SENT);
    REQUIRE(lobby.host.team_count() == 1);
    CHECK_FALSE(lobby.host.next_round_shows());
    CHECK_FALSE(lobby.host.can_press_ready());
    lobby.host.press_ready();
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK_FALSE(lobby.host.can_start_next_round());
    CHECK_FALSE(lobby.host.start_next_round(2));
    CHECK(lobby.host.stage() == HostStage::END_SCREEN);
    CHECK(lobby.host.can_go_back_to_lobby());
}

TEST_CASE("the end screen counts allied groups, not teams: the host's two teams of one colour are one side",
          "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");
    lobby.team(slot, "Alpha");
    // A second team of the host's takes the colour of its first.
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    REQUIRE(lobby.host.bring_team(0, stored_team("Krety")));
    const std::vector<lobby::LobbyTeam> teams = lobby.host.teams();
    REQUIRE(teams.size() == 3);
    REQUIRE(teams[1].data[lobby::team::COLOUR] == teams[2].data[lobby::team::COLOUR]);
    REQUIRE(teams[0].data[lobby::team::COLOUR] != teams[1].data[lobby::team::COLOUR]);
    all_ready(lobby);
    REQUIRE(lobby.host.start(1));
    lobby.host.take_back(slot, lobby.host.hand_over(slot));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    lobby.from(slot, lobby::word_message(Opcode::RETURNED, 1));
    CHECK(lobby.host.next_round_shows());

    // A leaves with Alpha: two teams are left, in one group, fewer than the
    // round had.
    lobby.host.connection_lost(slot);
    lobby.host.pass(ALL_SENT);
    REQUIRE(lobby.host.team_count() == 2);
    CHECK_FALSE(lobby.host.next_round_shows());
    CHECK_FALSE(lobby.host.can_start_next_round());
}

TEST_CASE("after a round of one allied group, every team allied, one group is enough for the next", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");
    lobby.team(slot, "Alpha");
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    // Every team in one colour: one group, which is enough in the lobby.
    lobby.host.step_colour(1, -1, false);
    all_ready(lobby);
    REQUIRE(lobby.host.start(1));
    lobby.host.take_back(slot, lobby.host.hand_over(slot));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = 0, .counted = true});
    lobby.from(slot, lobby::word_message(Opcode::RETURNED, 1));
    CHECK(lobby.host.next_round_shows());
    lobby.from(slot, lobby::ready_flag({.ready = 1, .row = 1}));
    lobby.host.press_ready();
    CHECK(lobby.host.can_start_next_round());
}

TEST_CASE("a host whose players left with every team starts no next round", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("A");
    lobby.team(slot, "Alpha");
    all_ready(lobby);
    REQUIRE(lobby.host.start(1));
    lobby.host.take_back(slot, lobby.host.hand_over(slot));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    lobby.host.connection_lost(slot);
    lobby.host.pass(ALL_SENT);
    REQUIRE(lobby.host.everyone_back());
    REQUIRE(lobby.host.team_count() == 0);
    CHECK_FALSE(lobby.host.can_press_ready());
    CHECK_FALSE(lobby.host.can_start_next_round());
    CHECK_FALSE(lobby.host.start_next_round(2));
}

TEST_CASE("the end screen's messages", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::NEXT_ROUND);

    SECTION("a row out of the table, a short RETURNED") {
        lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 13));
        lobby.from(match.a, lobby::word_message(Opcode::RETURNED, -1));
        const auto rows = lobby::returned_rows(back_rows({0}));
        CHECK(lobby.to(match.b) == std::vector<Bytes>{rows, rows});
        lobby.from(match.a, hex("25 00 01 00 00"));
        CHECK(lobby.to(match.b).empty());
        CHECK_FALSE(lobby.host.everyone_back());
    }

    SECTION("a quit is taken") {
        lobby.from(match.a, lobby::word_message(Opcode::QUITTING, 1));
        CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::word_message(Opcode::QUIT_TAKEN, 0)});
        CHECK(lobby.to(match.b).empty());
    }

    SECTION("chat and READY as in the lobby") {
        lobby.from(match.a, lobby::chat("GLB:A:ALL:gg"));
        CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::chat("GLB:A:ALL:gg")});
        lobby.from(match.a, lobby::ready_flag({.ready = 0, .row = 1}));
        CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = 1})});
        CHECK(lobby.host.rows()[1][lobby::row::READY] == 0);
    }

    SECTION("nothing else") {
        lobby.from(match.a, lobby::team_added(1, team_data("Gamma", 1)));
        lobby.from(match.a, lobby::word_message(Opcode::ROUND_WINNER, -1));
        lobby.from(match.a, hex("00"));
        CHECK(lobby.to(match.a).empty());
        CHECK(lobby.to(match.b).empty());
        CHECK(lobby.host.team_count() == 3);
    }

    SECTION("the host's chat") {
        lobby.host.say("GLB:Host:ALL:gg");
        CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::chat("GLB:Host:ALL:gg")});
        lobby.host.say_to(1, "PRV:Host:A:x");
        CHECK(lobby.to(match.a).empty());
    }
}

TEST_CASE("a player leaving between rounds", "[lobby][host]") {
    Match match(500, host_options(), true);
    Lobby& lobby = match.lobby;
    REQUIRE(lobby.host.step(match.c) == SlotStep::CLOSED);
    match.played(RoundEnd::NEXT_ROUND);
    CHECK(lobby.host.lost_rows().empty());

    // Gone: back at once, but out only once everyone is back.
    lobby.host.connection_lost(match.b);
    CHECK(lobby.host.lost_rows() == std::vector<std::size_t>{2});
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.lost_rows() == std::vector<std::size_t>{2});
    CHECK(lobby.host.rows()[2][lobby::row::LOADED] == 1);
    CHECK(lobby.host.rows()[2][lobby::row::PRESENT] == 1);
    CHECK(lobby.host.row_of(match.b) == 2);
    CHECK(lobby.to(match.a).empty());

    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    lobby.clear();
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::player_left(2), lobby::returned_rows(back_rows({0, 1}))});
    CHECK(lobby.host.step(match.b) == SlotStep::FREE);
    CHECK(lobby.host.row_of(match.b) == -1);
    CHECK(lobby.host.lost_rows().empty());
    CHECK(lobby.host.player_count() == 2);
    CHECK(lobby.host.team_count() == 2);
    CHECK(lobby.host.step(match.c) == SlotStep::FREE);

    // A host that pressed ready is not ready once a player leaves, and every
    // player is told.
    lobby.host.press_ready();
    lobby.clear();
    lobby.host.connection_lost(match.a);
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.player_count() == 1);
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
}

TEST_CASE("a player who says it leaves between rounds is told from one whose connection is lost", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::NEXT_ROUND);

    // B's QUITTING: nothing until its connection goes, then a row that
    // left, not a lost one.
    lobby.from(match.b, lobby::word_message(Opcode::QUITTING, 2));
    CHECK(lobby.host.left_rows().empty());
    lobby.host.connection_lost(match.b);
    CHECK(lobby.host.left_rows() == std::vector<std::size_t>{2});
    CHECK(lobby.host.lost_rows().empty());
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.left_rows() == std::vector<std::size_t>{2});

    // Once everyone else is back the row goes.
    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.host.left_rows().empty());
    REQUIRE(lobby.host.step(match.b) == SlotStep::FREE);

    // Back in the lobby, the next player in B's slot is a new one: its
    // connection gone, its row is lost.
    REQUIRE(lobby.host.back_to_lobby());
    const std::size_t d = lobby.joined("D");
    REQUIRE(d == match.b);
    lobby.host.connection_lost(d);
    CHECK(lobby.host.lost_rows() == std::vector<std::size_t>{static_cast<std::size_t>(lobby.host.row_of(d))});
    CHECK(lobby.host.left_rows().empty());
}

TEST_CASE("the end screen's pass with bytes still to send", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::NEXT_ROUND);
    std::array<std::size_t, lobby::HOST_SLOTS> unsent{};
    unsent.at(match.a) = 1;
    lobby.host.return_call();
    lobby.host.pass(unsent);
    CHECK(lobby.to(match.b).size() == 1);
    CHECK_FALSE(lobby.host.map_pending(match.a));
}

TEST_CASE("the match-over screen", "[lobby][host]") {
    Match match(60);
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::MATCH_OVER, colour_of(lobby.host, "Alpha"), true);
    CHECK(lobby.host.stage() == HostStage::MATCH_OVER);
    CHECK(lobby.host.calling_back());
    CHECK(wins_of(lobby.host, "Alpha") == 1);
    CHECK_FALSE(lobby.host.start_next_round(1));
    // Too old for the end screen's way back, which this one doesn't ask.
    CHECK(lobby.host.rows_too_old_to_go_back() == std::vector<std::size_t>{2});

    // Chat goes to the others as it is, and is shown.
    lobby.from(match.a, lobby::chat("anything"));
    CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::chat("anything")});
    CHECK(lobby.to(match.a).empty());
    CHECK(lobby.host.chat().back().text == "anything");
    lobby.from(match.a, hex("00 00"));
    lobby.from(match.a, hex("00"));
    lobby.from(match.a, lobby::ready_flag({.ready = 0, .row = 1}));
    lobby.from(match.a, lobby::word_message(Opcode::QUITTING, 1));
    CHECK(lobby.to(match.a).empty());
    CHECK(lobby.to(match.b).empty());

    // The host's own chat box sends here too.
    lobby.host.say("GLB:Host:ALL:x");
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::chat("GLB:Host:ALL:x")});
    CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::chat("GLB:Host:ALL:x")});
    CHECK(lobby.host.chat().back().text == "x");

    // A player leaving: PLAYER_LEFT only.
    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::returned_rows(back_rows({0, 1}))});
    CHECK_FALSE(lobby.host.can_go_back_to_lobby());
    lobby.host.connection_lost(match.b);
    lobby.host.pass(ALL_SENT);
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::player_left(2)});
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);

    // Back to the lobby: no version check here.
    REQUIRE(lobby.host.can_go_back_to_lobby());
    REQUIRE(lobby.host.back_to_lobby());
    CHECK(lobby.host.stage() == HostStage::LOBBY);
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::bare(Opcode::BACK_TO_LOBBY)});
    CHECK(wins_of(lobby.host, "Alpha") == 0);
    // Nobody is ready or back in the lobby but the host's own row, which is
    // back, and no message said so.
    for (std::size_t row = 0; row < lobby.host.rows().size(); ++row) {
        const lobby::PlayerRow& player = lobby.host.rows().at(row);
        CHECK(player[lobby::row::READY] == 0);
        CHECK(player[lobby::row::LOADED] == (row == 0 ? 1 : 0));
    }
    CHECK(lobby.host.rows()[1][lobby::row::PRESENT] == 1);

    // A player is ready again on its own READY, which the host echoes.
    lobby.from(match.a, lobby::ready_flag({.ready = 1, .row = 1}));
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);
    CHECK(lobby.to(match.a) == std::vector<Bytes>{lobby::ready_flag({.ready = 1, .row = 1})});
}

TEST_CASE("back to the lobby from the end screen", "[lobby][host]") {
    const std::int32_t version = GENERATE(66, 67, 133, 134);
    Match match(version);
    Lobby& lobby = match.lobby;
    match.played(RoundEnd::NEXT_ROUND, colour_of(lobby.host, "Alpha"), true);
    match.back();
    CHECK(wins_of(lobby.host, "Alpha") == 1);
    CHECK(lobby.host.can_go_back_to_lobby() == (version >= 67));
    CHECK(lobby.host.rows_too_old_to_go_back() ==
          (version >= 67 ? std::vector<std::size_t>{} : std::vector<std::size_t>{2}));

    if (version < 67) {
        CHECK_FALSE(lobby.host.back_to_lobby());
        CHECK(lobby.host.stage() == HostStage::END_SCREEN);
        return;
    }

    REQUIRE(lobby.host.back_to_lobby());
    CHECK_FALSE(lobby.host.back_to_lobby());
    CHECK(lobby.host.stage() == HostStage::LOBBY);
    CHECK_FALSE(lobby.host.calling_back());
    CHECK(wins_of(lobby.host, "Alpha") == 0);
    CHECK(lobby.host.player_count() == 3);
    CHECK(lobby.host.team_count() == 3);

    // A generated map's name again for the builds before 134.
    const Bytes back = lobby::bare(Opcode::BACK_TO_LOBBY);
    CHECK(lobby.to(match.a) == std::vector<Bytes>{back});
    const auto expected = version < 134 ? std::vector<Bytes>{back, lobby::map_descriptor(map_name("Generated"))}
                                        : std::vector<Bytes>{back};
    CHECK(lobby.to(match.b) == expected);

    // Players may join again, and the lobby starts the next match.
    const std::size_t c = lobby.joined("C");
    CHECK(lobby.host.row_of(c) == 3);
    lobby.host.end_game();
    CHECK(lobby.host.stage() == HostStage::LOBBY);
}

TEST_CASE("back to the lobby with a map file", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.map.named.reset();
    options.map.file.assign(100, 7);
    Match match(100, options);
    match.played(RoundEnd::NEXT_ROUND);
    match.back();
    REQUIRE(match.lobby.host.back_to_lobby());
    CHECK(match.lobby.to(match.b) == std::vector<Bytes>{lobby::bare(Opcode::BACK_TO_LOBBY)});
}

TEST_CASE("the host leaves between rounds", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;
    match.played(GENERATE(RoundEnd::NEXT_ROUND, RoundEnd::MATCH_OVER));
    REQUIRE(lobby.host.return_call());
    lobby.host.end_game();
    CHECK(lobby.host.stage() == HostStage::ENDED);
    CHECK(lobby.to(match.a).empty());
    CHECK(lobby.host.step(match.a) == SlotStep::CLOSED);
}

TEST_CASE("the streams come back from the round", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;

    // Not before the round.
    framing::Receiver early(framing::Channel::LOBBY);
    early.push(framed(lobby::word_message(Opcode::RETURNED, 2)));
    lobby.host.end_game();
    CHECK(lobby.host.stage() == HostStage::PLAYING);

    // A stream on the game's channel, holding a RETURNED already: read on
    // the lobby's channel once the screen opens.
    framing::Receiver stream = lobby.host.hand_over(match.a);
    stream.set_channel(framing::Channel::GAME);
    stream.push(framed(lobby::word_message(Opcode::RETURNED, 1)));
    lobby.host.take_back(match.a, std::move(stream));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK(lobby.host.rows()[1][lobby::row::LOADED] == 1);
    CHECK(lobby.to(match.b) == std::vector<Bytes>{lobby::returned_rows(back_rows({0, 1}))});

    lobby.host.take_back(match.b, std::move(early));
    CHECK(lobby.host.rows()[2][lobby::row::LOADED] == 0);
}

TEST_CASE("a lobby message kept in the game too large for the lobby holds back the ones after it", "[lobby][host]") {
    Match match;
    Lobby& lobby = match.lobby;

    // In the game the round's session reads A's stream, which keeps the lobby
    // messages that arrive: one too large for the lobby's receive, a RETURNED.
    framing::Receiver stream = lobby.host.hand_over(match.a);
    stream.set_channel(framing::Channel::GAME);
    stream.push(framing::frame(framing::Channel::LOBBY, Bytes(lobby::MAX_MESSAGE_SIZE)));
    stream.push(framed(lobby::word_message(Opcode::RETURNED, 1)));
    CHECK_FALSE(stream.receive(0x40B).has_value());
    REQUIRE(stream.kept_count() == 2);

    // Back on the end screen the large one stays kept, and the RETURNED
    // behind it with it, however many times the host reads.
    lobby.host.take_back(match.a, std::move(stream));
    lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
    CHECK(lobby.host.stage() == HostStage::END_SCREEN);
    lobby.from(match.a, lobby::word_message(Opcode::RETURNED, 1));
    CHECK(lobby.host.rows()[1][lobby::row::LOADED] == 0);
}

TEST_CASE("a game with WORMHEAD rules greets every joining player with them", "[lobby][host]") {
    const Bytes rules = hex("01 02 03");
    lobby::HostOptions options = host_options();
    options.wormhead_rules = rules;
    const bool password = GENERATE(false, true);
    if (password) {
        options.password = "secret";
    }

    Lobby lobby(options);
    CHECK(lobby.host.wormhead_rules() == rules);
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    constexpr lobby::Milliseconds STARTED = 12000;
    lobby.host.tick(STARTED);
    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::wormhead_greeting(rules).value()});
    CHECK(lobby.host.step(slot) == SlotStep::GREETED);

    SECTION("wormhead answers, and the join goes on") {
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));

        if (password) {
            CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::PASSWORD_REQUIRED)});
            CHECK(lobby.host.step(slot) == SlotStep::PASSWORD);
            lobby.from(slot, lobby::password_answer("secret"));
        }

        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
        CHECK(lobby.host.step(slot) == SlotStep::ACCEPTED);

        // A second answer is passed over.
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
        CHECK(lobby.to(slot).empty());
        CHECK(lobby.host.step(slot) == SlotStep::ACCEPTED);
    }

    SECTION("a WA.exe player does not answer, and is refused as a build WA.exe cannot talk to") {
        lobby.host.tick(STARTED - 1);
        CHECK(lobby.to(slot).empty());
        CHECK(lobby.host.step(slot) == SlotStep::GREETED);
        for (const lobby::Milliseconds elapsed : {10, 87, 320, 4000, 4999}) {
            lobby.host.tick(STARTED + elapsed);
            lobby.host.pass(ALL_SENT);
            CHECK(lobby.host.step(slot) == SlotStep::GREETED);
        }

        CHECK(lobby.to(slot).empty());
        lobby.host.tick(STARTED + lobby::GREETING_TIMEOUT);
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PROTOCOL)});
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
        lobby.host.pass(ALL_SENT);
        CHECK(lobby.host.step(slot) == SlotStep::FREE);
    }

    SECTION("a lost connection is not refused by the greeting timer") {
        lobby.host.connection_lost(slot);
        lobby.host.tick(STARTED + lobby::GREETING_TIMEOUT);
        CHECK(lobby.to(slot).empty());
        CHECK(lobby.host.step(slot) == SlotStep::GREETED);
    }

    SECTION("an answer with trailing bytes is refused") {
        Bytes answer = lobby::bare(Opcode::WORMHEAD_ANSWER);
        answer.push_back(0);
        lobby.from(slot, answer);
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PROTOCOL)});
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
    }

    SECTION("a second request closes the slot") {
        lobby.from(slot, join("Worm"));
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
    }

    SECTION("other lobby messages leave the greeting deadline in place") {
        lobby.host.tick(STARTED + 4000);
        lobby.from(slot, lobby::bare(Opcode::PING));
        CHECK(lobby.host.step(slot) == SlotStep::GREETED);
        CHECK(lobby.to(slot).empty());
        lobby.host.tick(STARTED + lobby::GREETING_TIMEOUT);
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PROTOCOL)});
    }

    SECTION("starting the game closes a join still waiting for its answer") {
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        REQUIRE(lobby.host.start(5));
        CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
    }
}

TEST_CASE("a game without WORMHEAD rules greets nobody and passes over an answer", "[lobby][host]") {
    Lobby lobby;
    CHECK(lobby.host.wormhead_rules().empty());
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
    CHECK(lobby.to(slot).empty());
    CHECK(lobby.host.step(slot) == SlotStep::JOINING);
    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
}

TEST_CASE("a game with rules that cannot fit a greeting refuses the join without admitting the player",
          "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.wormhead_rules.resize(lobby::MAX_MESSAGE_SIZE);
    Lobby lobby(options);
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    lobby.from(slot, join("Worm"));
    CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::WRONG_PROTOCOL)});
    CHECK(lobby.host.step(slot) == SlotStep::CLOSED);
}

TEST_CASE("a lobby::Client joins a game with WORMHEAD rules", "[lobby][host]") {
    lobby::HostOptions options = host_options();
    options.password = "secret";
    options.wormhead_rules = hex("57 48 01");
    Lobby lobby(options);
    lobby::Client client({.nick = "Me",
                          .game_id = "extern",
                          .password = "secret",
                          .flag = 1,
                          .version = {},
                          .seed = 7,
                          .plays_wormhead_rules = [](std::span<const std::uint8_t>) { return true; }},
                         lobby.schemes, 0);
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();

    client.connected(0);
    for (int round = 0; round < 8; ++round) {
        lobby.host.received(slot, client.take_outgoing());
        lobby.host.pass(ALL_SENT);
        client.received(lobby.host.take_outgoing(slot), 1);
    }

    CHECK(client.step() == lobby::Step::LOBBY);
    CHECK(client.wormhead_rules() == hex("57 48 01"));
    CHECK(lobby.host.step(slot) == SlotStep::LOBBY);
}

TEST_CASE("a WA compatibility lobby refuses WORMHEAD rules updates and sends nothing", "[lobby][host]") {
    Lobby lobby;
    const std::size_t slot = lobby.joined("Worm");
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.host.press_ready();
    lobby.clear();

    CHECK_FALSE(lobby.host.set_wormhead_rules(hex("01 02")));
    CHECK(lobby.host.wormhead_rules().empty());
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
    CHECK(lobby.to(slot).empty());
}

TEST_CASE("a WORMHEAD lobby rejects invalid rules updates and leaves state unchanged", "[lobby][host]") {
    const Bytes initial = hex("01");
    lobby::HostOptions options = host_options();
    options.wormhead_rules = initial;

    SECTION("empty or oversized rules") {
        Lobby lobby(options);
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join("Worm"));
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
        lobby.from(slot, player_info("Worm"));
        REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        lobby.host.press_ready();
        lobby.clear();

        CHECK_FALSE(lobby.host.set_wormhead_rules({}));
        CHECK_FALSE(lobby.host.set_wormhead_rules(Bytes(lobby::MAX_MESSAGE_SIZE, 1)));
        CHECK(lobby.host.wormhead_rules() == initial);
        CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
        CHECK(lobby.to(slot).empty());
    }

    SECTION("a locked scheme") {
        options.scheme_locked = true;
        Lobby lobby(options);
        CHECK_FALSE(lobby.host.set_wormhead_rules(hex("01 02")));
        CHECK(lobby.host.wormhead_rules() == initial);
    }

    SECTION("outside the lobby stage") {
        Lobby lobby(options);
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        REQUIRE(lobby.host.start(5));
        CHECK_FALSE(lobby.host.set_wormhead_rules(hex("01 02")));
        CHECK(lobby.host.wormhead_rules() == initial);

        lobby.host.round_played({.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false});
        CHECK_FALSE(lobby.host.set_wormhead_rules(hex("01 02")));
        CHECK(lobby.host.wormhead_rules() == initial);

        lobby.host.end_game();
        CHECK_FALSE(lobby.host.set_wormhead_rules(hex("01 02")));
        CHECK(lobby.host.wormhead_rules() == initial);
    }
}

TEST_CASE("new rules and their scheme are taken together or not at all", "[lobby][host]") {
    const Bytes initial = hex("01");
    const Bytes updated = hex("01 02 03");
    const lobby::HostedScheme scheme{.builtin = 3, .modified = false, .body = {}, .oldest_version = -7};
    lobby::HostOptions options = host_options();
    options.wormhead_rules = initial;

    const auto joined = [&initial](Lobby& lobby) {
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join("Worm"));
        REQUIRE(lobby.to(slot) == std::vector<Bytes>{lobby::wormhead_greeting(initial).value()});
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
        lobby.from(slot, player_info("Worm"));
        REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
        REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
        lobby.host.press_ready();
        lobby.clear();
        return slot;
    };

    SECTION("in the lobby the rules go, then the scheme") {
        Lobby lobby(options);
        const std::size_t slot = joined(lobby);
        REQUIRE(lobby.host.set_scheme_with_rules(scheme, updated));
        CHECK(lobby.host.wormhead_rules() == updated);
        CHECK(lobby.host.scheme().builtin == 3);
        CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
        CHECK(lobby.to(slot) ==
              std::vector<Bytes>{lobby::wormhead_rules_update(updated).value(), lobby::builtin_scheme(3)});
    }

    SECTION("with the rules the lobby has, the scheme goes alone") {
        Lobby lobby(options);
        const std::size_t slot = joined(lobby);
        REQUIRE(lobby.host.set_scheme_with_rules(scheme, initial));
        CHECK(lobby.host.wormhead_rules() == initial);
        CHECK(lobby.host.scheme().builtin == 3);
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::builtin_scheme(3)});
    }

    SECTION("rules that don't read leave the scheme") {
        Lobby lobby(options);
        const std::size_t slot = joined(lobby);
        CHECK_FALSE(lobby.host.set_scheme_with_rules(scheme, {}));
        CHECK(lobby.host.wormhead_rules() == initial);
        CHECK(lobby.host.scheme().builtin == 5);
        CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
        CHECK(lobby.to(slot).empty());
    }

    SECTION("a locked scheme leaves both") {
        options.scheme_locked = true;
        Lobby lobby(options);
        const std::size_t slot = joined(lobby);
        CHECK_FALSE(lobby.host.set_scheme_with_rules(scheme, updated));
        CHECK(lobby.host.wormhead_rules() == initial);
        CHECK(lobby.host.scheme().builtin == 5);
        CHECK(lobby.to(slot).empty());
    }

    SECTION("a WA compatibility lobby leaves its scheme") {
        Lobby lobby;
        const std::size_t slot = lobby.joined("Worm");
        CHECK_FALSE(lobby.host.set_scheme_with_rules(scheme, updated));
        CHECK(lobby.host.wormhead_rules().empty());
        CHECK(lobby.host.scheme().builtin == 5);
        CHECK(lobby.to(slot).empty());
    }
}

TEST_CASE("a WORMHEAD lobby updates rules, clears ready flags, and keeps mid-handshake joiners current",
          "[lobby][host]") {
    const Bytes initial = hex("01");
    const Bytes updated = hex("01 02 03");
    lobby::HostOptions options = host_options();
    options.password = "secret";
    options.wormhead_rules = initial;
    Lobby lobby(options);

    const auto join_to_lobby = [&lobby, &initial](std::string_view nick) {
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join(nick));
        REQUIRE(lobby.to(slot) == std::vector<Bytes>{lobby::wormhead_greeting(initial).value()});
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
        REQUIRE(lobby.to(slot) == std::vector<Bytes>{lobby::bare(Opcode::PASSWORD_REQUIRED)});
        lobby.from(slot, lobby::password_answer("secret"));
        REQUIRE(lobby.to(slot) == std::vector<Bytes>{lobby::accepted(500)});
        lobby.from(slot, player_info(nick));
        REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
        lobby.clear();
        return slot;
    };

    const std::size_t joined = join_to_lobby("Joined");
    const auto joined_row = static_cast<std::size_t>(lobby.host.row_of(joined));
    const std::size_t lost = join_to_lobby("Lost");
    lobby.host.connection_lost(lost);

    // Prepare three mid-handshake slots in GREETED, PASSWORD, and ACCEPTED.
    const std::size_t greeted = lobby.host.accept(LOOPBACK).value();
    lobby.from(greeted, join("Greeted"));
    REQUIRE(lobby.to(greeted) == std::vector<Bytes>{lobby::wormhead_greeting(initial).value()});
    REQUIRE(lobby.host.step(greeted) == SlotStep::GREETED);

    const std::size_t waiting_password = lobby.host.accept(LOOPBACK).value();
    lobby.from(waiting_password, join("Pwd"));
    lobby.from(waiting_password, lobby::bare(Opcode::WORMHEAD_ANSWER));
    static_cast<void>(lobby.to(waiting_password));
    REQUIRE(lobby.host.step(waiting_password) == SlotStep::PASSWORD);

    const std::size_t waiting_info = lobby.host.accept(LOOPBACK).value();
    lobby.from(waiting_info, join("Info"));
    lobby.from(waiting_info, lobby::bare(Opcode::WORMHEAD_ANSWER));
    lobby.from(waiting_info, lobby::password_answer("secret"));
    static_cast<void>(lobby.to(waiting_info));
    REQUIRE(lobby.host.step(waiting_info) == SlotStep::ACCEPTED);

    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.host.press_ready();
    lobby.from(joined, lobby::ready_flag({.ready = 1, .row = lobby.host.row_of(joined)}));
    lobby.clear();
    REQUIRE(lobby.host.rows()[0][lobby::row::READY] == 1);
    REQUIRE(lobby.host.rows()[joined_row][lobby::row::READY] == 1);

    // Equal rules are a no-op: no wire traffic and ready flags stay set.
    CHECK(lobby.host.set_wormhead_rules(initial));
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 1);
    CHECK(lobby.host.rows()[joined_row][lobby::row::READY] == 1);
    CHECK(lobby.to(joined).empty());

    // Changing rules broadcasts to joined slots only and clears ready flags.
    CHECK(lobby.host.set_wormhead_rules(updated));
    CHECK(lobby.host.wormhead_rules() == updated);
    CHECK(lobby.host.rows()[0][lobby::row::READY] == 0);
    CHECK(lobby.host.rows()[joined_row][lobby::row::READY] == 0);
    CHECK(lobby.to(joined) == std::vector<Bytes>{lobby::wormhead_rules_update(updated).value()});
    CHECK(lobby.to(lost).empty());
    CHECK(lobby.to(greeted).empty());
    CHECK(lobby.to(waiting_password).empty());
    CHECK(lobby.to(waiting_info).empty());

    // Each mid-handshake slot receives the updated rules on welcome().
    lobby.from(greeted, lobby::bare(Opcode::WORMHEAD_ANSWER));
    CHECK(lobby.to(greeted) == std::vector<Bytes>{lobby::bare(Opcode::PASSWORD_REQUIRED)});
    lobby.from(greeted, lobby::password_answer("secret"));
    static_cast<void>(lobby.to(greeted));
    lobby.from(greeted, player_info("Greeted"));
    const auto greeted_welcome = lobby.to(greeted);
    CHECK(std::ranges::count(greeted_welcome, lobby::wormhead_rules_update(updated).value()) == 1);

    lobby.from(waiting_password, lobby::password_answer("secret"));
    static_cast<void>(lobby.to(waiting_password));
    lobby.from(waiting_password, player_info("Pwd"));
    const auto password_welcome = lobby.to(waiting_password);
    CHECK(std::ranges::count(password_welcome, lobby::wormhead_rules_update(updated).value()) == 1);

    lobby.from(waiting_info, player_info("Info"));
    const auto info_welcome = lobby.to(waiting_info);
    CHECK(std::ranges::count(info_welcome, lobby::wormhead_rules_update(updated).value()) == 1);

    // A player joining after the change receives the new rules in its greeting.
    lobby.host.connection_lost(lost);
    lobby.host.pass(ALL_SENT);
    const std::size_t fresh = lobby.host.accept(LOOPBACK).value();
    lobby.from(fresh, join("Fresh"));
    CHECK(lobby.to(fresh) == std::vector<Bytes>{lobby::wormhead_greeting(updated).value()});
}

TEST_CASE("a lobby::Client updates WORMHEAD rules mid-lobby and leaves if an update is unplayable", "[lobby][host]") {
    const Bytes initial = hex("57 48 01");
    const Bytes playable = hex("57 48 02");
    const Bytes unplayable = hex("57 48 03");
    lobby::HostOptions options = host_options();
    options.password = "secret";
    options.wormhead_rules = initial;
    Lobby lobby(options);

    const auto make_client = [&lobby, &unplayable](std::string_view nick) {
        return lobby::Client(
            {.nick = std::string(nick),
             .game_id = "extern",
             .password = "secret",
             .flag = 1,
             .version = {},
             .seed = 7,
             .plays_wormhead_rules =
                 [unplayable](std::span<const std::uint8_t> rules) { return !std::ranges::equal(rules, unplayable); }},
            lobby.schemes, 0);
    };
    const auto settle = [&lobby](lobby::Client& client, std::size_t slot) {
        for (int round = 0; round < 8; ++round) {
            lobby.host.received(slot, client.take_outgoing());
            lobby.host.pass(ALL_SENT);
            client.received(lobby.host.take_outgoing(slot), 1);
        }
    };

    lobby::Client joined = make_client("Joined");
    const std::size_t joined_slot = lobby.host.accept(LOOPBACK).value();
    joined.connected(0);
    settle(joined, joined_slot);
    REQUIRE(joined.step() == lobby::Step::LOBBY);
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.host.press_ready();
    settle(joined, joined_slot);
    REQUIRE(joined.press_ready());
    settle(joined, joined_slot);
    REQUIRE(joined.own_ready());
    REQUIRE(lobby.host.rows()[1][lobby::row::READY] == 1);

    // A client waiting for its player info receives the update in welcome().
    lobby::Client pending = make_client("Pending");
    const std::size_t pending_slot = lobby.host.accept(LOOPBACK).value();
    pending.connected(0);
    lobby.host.received(pending_slot, pending.take_outgoing());
    pending.received(lobby.host.take_outgoing(pending_slot), 1);
    lobby.host.received(pending_slot, pending.take_outgoing());
    pending.received(lobby.host.take_outgoing(pending_slot), 1);
    lobby.host.received(pending_slot, pending.take_outgoing());
    pending.received(lobby.host.take_outgoing(pending_slot), 1);
    REQUIRE(lobby.host.step(pending_slot) == SlotStep::ACCEPTED);

    REQUIRE(lobby.host.set_wormhead_rules(playable));
    settle(joined, joined_slot);
    settle(pending, pending_slot);
    // Updating to playable rules lets both clients acknowledge, ready up, and start.
    CHECK(joined.step() == lobby::Step::LOBBY);
    CHECK(joined.wormhead_rules() == playable);
    CHECK_FALSE(joined.own_ready());
    CHECK(pending.step() == lobby::Step::LOBBY);
    CHECK(pending.wormhead_rules() == playable);
    lobby.host.press_ready();
    REQUIRE(joined.press_ready());
    REQUIRE(pending.press_ready());
    settle(joined, joined_slot);
    settle(pending, pending_slot);
    CHECK(lobby.host.start_plan().can_start());

    // Updating to unplayable rules disconnects the client cleanly.
    REQUIRE(lobby.host.set_wormhead_rules(unplayable));
    settle(joined, joined_slot);
    CHECK(joined.end() == lobby::End::UNPLAYABLE_RULES);
    CHECK(joined.wormhead_rules() == playable);
}

TEST_CASE("a WORMHEAD lobby requires ordered acknowledgements before ready or start", "[lobby][host]") {
    const Bytes rules_a = hex("01");
    const Bytes rules_b = hex("02");
    const Bytes rules_c = hex("03");
    lobby::HostOptions options = host_options();
    options.wormhead_rules = rules_a;
    Lobby lobby(options);

    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    lobby.from(slot, join("Worm"));
    lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
    lobby.from(slot, player_info("Worm"));
    REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
    const std::int32_t row = lobby.host.row_of(slot);
    const auto row_index = static_cast<std::size_t>(row);
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.clear();

    SECTION("an in-flight ready under old rules is ignored until the update is acknowledged") {
        REQUIRE(lobby.host.set_wormhead_rules(rules_b));
        lobby.host.press_ready();
        lobby.clear();

        // An unacknowledging or older peer cannot become ready or start.
        lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
        CHECK(lobby.host.rows()[row_index][lobby::row::READY] == 0);
        CHECK(lobby.to(slot).empty());
        CHECK(lobby.host.start_plan().readiness == Readiness::CANNOT_START);
        CHECK_FALSE(lobby.host.start(7));

        // Unreadying is still accepted and echoed.
        lobby.from(slot, lobby::ready_flag({.ready = 0, .row = row}));
        CHECK(lobby.to(slot) == std::vector<Bytes>{lobby::ready_flag({.ready = 0, .row = row})});

        // Malformed acknowledgements do not clear the pending update.
        Bytes bad_ack = lobby::bare(Opcode::WORMHEAD_RULES_ANSWER);
        bad_ack.push_back(0);
        lobby.from(slot, bad_ack);
        lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
        CHECK(lobby.host.rows()[row_index][lobby::row::READY] == 0);

        // Once acknowledged, a fresh ready is accepted and the match can start.
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        // An extra acknowledgement is ignored without underflow.
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
        CHECK(lobby.host.rows()[row_index][lobby::row::READY] == 1);
        CHECK(lobby.host.start(7));
    }

    SECTION("rapid updates require matching acknowledgements before ready or start") {
        REQUIRE(lobby.host.set_wormhead_rules(rules_b));
        REQUIRE(lobby.host.set_wormhead_rules(rules_c));
        lobby.host.press_ready();
        lobby.clear();

        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
        CHECK(lobby.host.rows()[row_index][lobby::row::READY] == 0);
        CHECK(lobby.to(slot).empty());
        CHECK_FALSE(lobby.host.start(7));

        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
        CHECK(lobby.host.rows()[row_index][lobby::row::READY] == 1);
        CHECK(lobby.host.start(7));
    }

    SECTION("a lost unacknowledged peer does not block the remaining players") {
        REQUIRE(lobby.host.set_wormhead_rules(rules_b));
        lobby.host.connection_lost(slot);
        lobby.host.press_ready();
        CHECK_FALSE(lobby.host.start(7));
        lobby.host.pass(ALL_SENT);
        CHECK(lobby.host.start(7));
    }
}

TEST_CASE("a player whose game owes its answer to new rules for a while is named to the host", "[lobby][host]") {
    constexpr lobby::Milliseconds CHANGED = 50'000;
    lobby::HostOptions options = host_options();
    options.wormhead_rules = hex("01");
    Lobby lobby(options);
    const auto join_as = [&lobby](std::string_view nick) {
        const std::size_t slot = lobby.host.accept(LOOPBACK).value();
        lobby.from(slot, join(nick));
        lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
        lobby.from(slot, player_info(nick));
        REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
        return slot;
    };
    const std::size_t first = join_as("Worm");
    const std::size_t second = join_as("Slug");
    const auto first_row = static_cast<std::size_t>(lobby.host.row_of(first));
    const auto second_row = static_cast<std::size_t>(lobby.host.row_of(second));
    REQUIRE(first_row < second_row);
    using Rows = std::vector<std::size_t>;

    lobby.host.tick(CHANGED);
    CHECK(lobby.host.rows_late_with_rules().empty());
    REQUIRE(lobby.host.set_wormhead_rules(hex("02")));

    SECTION("nobody is named before the answer has had its time") {
        CHECK(lobby.host.rows_late_with_rules().empty());
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE - 1);
        CHECK(lobby.host.rows_late_with_rules().empty());
        // A clock that steps back names nobody either.
        lobby.host.tick(CHANGED - 1);
        CHECK(lobby.host.rows_late_with_rules().empty());
    }

    SECTION("an answer in time names nobody, and a late one takes the name away") {
        lobby.from(first, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
        lobby.from(second, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        CHECK(lobby.host.rows_late_with_rules().empty());
    }

    SECTION("every player without an answer is named, in the lobby's order") {
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{first_row, second_row});
    }

    SECTION("the time runs from the change, and again from each answer while more are owed") {
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE - 1);
        REQUIRE(lobby.host.set_wormhead_rules(hex("03")));
        // A second change gives no more time to a game that answered none.
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{first_row, second_row});

        // One answer of two: the game is there and only behind, so its time
        // starts again for the answer it still owes.
        lobby.from(first, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
        lobby.host.tick(CHANGED + 2 * lobby::RULES_ANSWER_GRACE - 1);
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
        lobby.host.tick(CHANGED + 2 * lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{first_row, second_row});
        lobby.from(first, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});

        // The next change starts the time for a player who owed none.
        REQUIRE(lobby.host.set_wormhead_rules(hex("04")));
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
        lobby.host.tick(CHANGED + 3 * lobby::RULES_ANSWER_GRACE - 1);
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
        lobby.host.tick(CHANGED + 3 * lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{first_row, second_row});
    }

    SECTION("a game that answers every change a little late is never named") {
        // The host changes the rules twice a second for five seconds, as with
        // a key held on a rule, and each answer of the first player's game
        // comes a second and a half after its change. The second player's
        // game answers none.
        constexpr lobby::Milliseconds BETWEEN_CHANGES = 500;
        constexpr lobby::Milliseconds ANSWER_AFTER = 1500;
        constexpr int CHANGES = 10;
        int changed = 1;
        int answered = 0;
        for (lobby::Milliseconds passed = BETWEEN_CHANGES; answered < CHANGES; passed += BETWEEN_CHANGES) {
            lobby.host.tick(CHANGED + passed);
            if (passed >= answered * BETWEEN_CHANGES + ANSWER_AFTER) {
                lobby.from(first, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
                ++answered;
            }

            if (changed < CHANGES) {
                REQUIRE(lobby.host.set_wormhead_rules({static_cast<std::uint8_t>(3 + changed)}));
                ++changed;
            }

            CAPTURE(passed);
            CHECK(lobby.host.rows_late_with_rules() ==
                  (passed < lobby::RULES_ANSWER_GRACE ? Rows{} : Rows{second_row}));
        }

        CHECK(changed == CHANGES);
        // With every answer in, the first player's game owes none.
        lobby.host.tick(CHANGED + 100 * lobby::RULES_ANSWER_GRACE);
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
    }

    SECTION("a player whose connection is lost is not named") {
        lobby.host.tick(CHANGED + lobby::RULES_ANSWER_GRACE);
        lobby.host.connection_lost(first);
        CHECK(lobby.host.rows_late_with_rules() == Rows{second_row});
    }
}

TEST_CASE("a mid-handshake joiner receiving updated rules in welcome must acknowledge them", "[lobby][host]") {
    const Bytes initial = hex("01");
    const Bytes updated = hex("02");
    lobby::HostOptions options = host_options();
    options.wormhead_rules = initial;
    Lobby lobby(options);

    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    lobby.from(slot, join("Worm"));
    lobby.from(slot, lobby::bare(Opcode::WORMHEAD_ANSWER));
    REQUIRE(lobby.host.step(slot) == SlotStep::ACCEPTED);

    REQUIRE(lobby.host.set_wormhead_rules(updated));
    lobby.from(slot, player_info("Worm"));
    REQUIRE(lobby.host.step(slot) == SlotStep::LOBBY);
    REQUIRE(lobby.host.bring_team(0, stored_team("Robaki")));
    lobby.host.press_ready();
    lobby.clear();

    const std::int32_t row = lobby.host.row_of(slot);
    lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
    CHECK(lobby.host.rows()[static_cast<std::size_t>(row)][lobby::row::READY] == 0);
    CHECK_FALSE(lobby.host.start(7));

    lobby.from(slot, lobby::bare(Opcode::WORMHEAD_RULES_ANSWER));
    lobby.from(slot, lobby::ready_flag({.ready = 1, .row = row}));
    CHECK(lobby.host.rows()[static_cast<std::size_t>(row)][lobby::row::READY] == 1);
    CHECK(lobby.host.start(7));
}

TEST_CASE("a lobby::Client plays a match with the host", "[lobby][host]") {
    Lobby lobby;
    lobby::Client client({.nick = "Me", .game_id = "extern", .password = {}, .flag = 1, .version = {}, .seed = 3},
                         lobby.schemes, 0);
    const std::size_t slot = lobby.host.accept(LOOPBACK).value();
    const auto settle = [&lobby, &client, slot] {
        for (int round = 0; round < 6; ++round) {
            lobby.host.received(slot, client.take_outgoing());
            lobby.host.pass(ALL_SENT);
            client.received(lobby.host.take_outgoing(slot), 1);
        }
    };
    client.connected(0);
    settle();
    REQUIRE(client.step() == lobby::Step::LOBBY);
    REQUIRE(client.bring_team(0, stored_team("Robaki")));
    REQUIRE(lobby.host.bring_team(0, stored_team("Hosts")));
    settle();
    REQUIRE(client.press_ready());
    lobby.host.press_ready();
    settle();
    REQUIRE(lobby.host.start(9));
    settle();
    REQUIRE(client.end() == lobby::End::STARTED);

    // Round one: the end screen.
    const lobby::RoundOver next{.end = RoundEnd::NEXT_ROUND, .winner_alliance = -1, .counted = false};
    lobby.host.take_back(slot, lobby.host.hand_over(slot));
    lobby.host.round_played(next);
    client.round_played(client.hand_over(), next, 2);
    settle();
    REQUIRE(lobby.host.return_call());
    settle();
    CHECK(client.step() == lobby::Step::END_SCREEN);
    CHECK(lobby.host.everyone_back());
    CHECK(client.everyone_back());

    // Round two: the host cleared every ready flag but told no one, so the
    // client's own flag still stands from the lobby. Its first press takes
    // it back, and the second sets it again.
    CHECK_FALSE(lobby.host.start_next_round(10));
    REQUIRE(client.press_ready());
    settle();
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 0);
    REQUIRE(client.press_ready());
    settle();
    CHECK(lobby.host.rows()[1][lobby::row::READY] == 1);
    lobby.host.press_ready();
    settle();
    REQUIRE(lobby.host.start_next_round(10));
    settle();
    REQUIRE(client.end() == lobby::End::STARTED);
    CHECK(client.next_round());

    // Then the match is over and the lobby comes back.
    const lobby::RoundOver over{.end = RoundEnd::MATCH_OVER, .winner_alliance = -1, .counted = false};
    lobby.host.take_back(slot, lobby.host.hand_over(slot));
    lobby.host.round_played(over);
    client.round_played(client.hand_over(), over, 3);
    lobby.host.return_call();
    settle();
    CHECK(client.step() == lobby::Step::MATCH_OVER);
    REQUIRE(lobby.host.back_to_lobby());
    settle();
    CHECK(client.step() == lobby::Step::LOBBY);
    CHECK(lobby.host.stage() == HostStage::LOBBY);
}
