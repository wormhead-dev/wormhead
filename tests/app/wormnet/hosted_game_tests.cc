// SPDX-License-Identifier: GPL-3.0-or-later
#include <native_sockets.hh>
#include <server/proxy_link.hh>
#include <wire_text.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/socket.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/network/udp_socket.hh>
#include <wh/protocol/lan/discovery.hh>
#include <wh/protocol/wormnet/irc.hh>
#include <wh/protocol/wormnet/listing.hh>
#include <wh/wormnet/game_list.hh>
#include <wh/wormnet/hosted_game.hh>
#include <wh/wormnet/listed_game.hh>

#include <support/fake_wormnat.hh>
#include <support/fake_wormnet.hh>
#include <support/loopback_ports.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::network::Endpoint;
using wh::network::StreamState;
using wh::network::TcpStream;
using wh::network::UdpSocket;
using wh::test::FakeWormnat;
using wh::test::FakeWormnet;
using wh::test::until;
using wh::wormnet::GameList;
using wh::wormnet::HostedError;
using wh::wormnet::HostedGame;
using wh::wormnet::HostedGameOptions;
using wh::wormnet::HostedPlayer;
using wh::wormnet::HostedStatus;
using wh::wormnet::ListedGame;

namespace {

namespace lan = wh::protocol::lan;

constexpr std::string_view THIS_MACHINE = "127.0.0.1";
// The game's id in the fake server's answer to a Create.
constexpr std::string_view GAME_ID = "3410";
// A game's seats, and some players more than them.
constexpr int SEATS = 6;
constexpr int MORE = 3;

// A WormNET, a proxy and a local network for a game to be hosted on, all on
// this machine, and the game's clock.
struct Hosting {
    FakeWormnet wormnet;
    FakeWormnat proxy;
    // Where the game's record is announced.
    UdpSocket announced = announced_at();
    std::uint16_t game_port = wh::test::free_port();
    std::uint16_t answer_port = wh::test::free_udp_port();
    std::int64_t now = 0;

    // A game on the local network alone.
    [[nodiscard]] HostedGameOptions local_game() const {
        HostedGameOptions options;
        options.name = "Garden";
        options.player = "Ola";
        options.game_at = {.address = wh::network::LOOPBACK, .port = game_port};
        options.local = wh::wormnet::HostedLocally{.answer_at = {.address = wh::network::LOOPBACK, .port = answer_port},
                                                   .announce_at = announced.local_endpoint()};
        return options;
    }

    // The same game on WormNET, hosted directly, listed at `address`.
    [[nodiscard]] HostedGameOptions direct_game(std::string_view address) const {
        HostedGameOptions options = wormnet_game();
        options.wormnet.value().proxy = std::nullopt;
        options.wormnet.value().address = address;
        return options;
    }

    // The same game on WormNET too.
    [[nodiscard]] HostedGameOptions wormnet_game() const {
        HostedGameOptions options = local_game();
        options.wormnet = wh::wormnet::HostedOnWormnet{
            .host = std::string(THIS_MACHINE),
            .port = wormnet.port(),
            .proxy = wh::wormnet::WormnatProxy{.host = std::string(THIS_MACHINE), .port = proxy.port()},
            .address = {},
            .channel = "#AnythingGoes",
            .country = {}};
        return options;
    }

    // Frames of the game, the server and the proxy until `done`. Whether it
    // came.
    [[nodiscard]] bool run(HostedGame& game, const std::function<bool()>& done) {
        return until([&] {
            wormnet.update();
            proxy.update();
            game.update(now);
            return done();
        });
    }

    [[nodiscard]] bool open(HostedGame& game) {
        return run(game, [&] { return game.status() == HostedStatus::OPEN; });
    }

    // Some frames more, for what must not happen to have its time.
    void run_on(HostedGame& game) {
        constexpr int FRAMES = 50;
        int frames = 0;
        REQUIRE(run(game, [&] { return ++frames > FRAMES; }));
    }

    // The next record announced, once it came.
    [[nodiscard]] lan::Game next_announced() {
        std::optional<wh::network::Datagram> datagram;
        REQUIRE(until([&] {
            datagram = announced.receive();
            return datagram.has_value();
        }));
        const auto game = lan::read_game(datagram.value().bytes);
        REQUIRE(game.has_value());
        return game.value();
    }

private:
    static UdpSocket announced_at() {
        auto socket = UdpSocket::open({.address = wh::network::LOOPBACK});
        REQUIRE(socket.has_value());
        return std::move(socket).value();
    }
};

std::vector<std::uint8_t> bytes_of(std::string_view text) { return wh::wormnet::bytes_of(text); }

// Updates both ends until `to` holds `size` bytes more, and gives them.
std::vector<std::uint8_t> receive(Hosting& hosting, HostedGame& game, TcpStream& from, TcpStream& to,
                                  std::size_t size) {
    std::vector<std::uint8_t> received;
    REQUIRE(hosting.run(game, [&] {
        from.update();
        to.update();
        const std::vector<std::uint8_t> more = to.take_received();
        received.insert(received.end(), more.begin(), more.end());
        return received.size() >= size;
    }));
    return received;
}

// The next player the game hands over, once it came.
HostedPlayer next_player(Hosting& hosting, HostedGame& game, const std::function<void()>& player_update) {
    std::optional<HostedPlayer> taken;
    REQUIRE(hosting.run(game, [&] {
        player_update();
        taken = game.take_player();
        return taken.has_value();
    }));
    return std::move(taken).value();
}

// The game's end of the next player's connection, once it came.
TcpStream next_player(Hosting& hosting, HostedGame& game, TcpStream& player) {
    return next_player(hosting, game, [&player] { player.update(); }).connection;
}

// `count` players more at the game's port at the proxy, once the proxy told
// of them all. The game has no frame meanwhile.
void join_through_proxy(Hosting& hosting, std::vector<TcpStream>& players, int count) {
    const int told = hosting.proxy.told + count;
    for (int player = 0; player < count; ++player) {
        players.emplace_back(std::string(THIS_MACHINE), hosting.proxy.game_port());
    }
    REQUIRE(until([&] {
        for (TcpStream& player : players) {
            player.update();
        }
        hosting.proxy.update();
        return hosting.proxy.told == told;
    }));
}

// How many players the game hands over now.
int take_players(HostedGame& game) {
    int taken = 0;
    while (game.take_player().has_value()) {
        ++taken;
    }
    return taken;
}

// Whether the game ends a player's connection.
bool let_go(Hosting& hosting, HostedGame& game, TcpStream& player) {
    return hosting.run(game, [&] {
        const StreamState state = player.update();
        return state == StreamState::CLOSED || state == StreamState::FAILED;
    });
}

// Whether a connection to `port` of this machine is refused.
bool refused(std::uint16_t port) {
    TcpStream stream(std::string(THIS_MACHINE), port);
    StreamState state = stream.state();
    const bool ended = until([&] {
        state = stream.update();
        return state == StreamState::FAILED || state == StreamState::OPEN;
    });
    return ended && state == StreamState::FAILED;
}

// Whether the game let go of its `port` of this machine: a listener takes it
// again. Quicker than a refused connection, which Windows tries again for
// seconds.
bool let_go_of(std::uint16_t port) {
    return wh::network::TcpListener::open({.address = wh::network::LOOPBACK, .port = port}).has_value();
}

}  // namespace

TEST_CASE("a game on the local network alone opens at once, and the lists find it", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.local_game();
    options.password = true;
    HostedGame game(options, hosting.now);

    CHECK(game.status() == HostedStatus::OPEN);
    CHECK(game.error() == HostedError::NONE);
    CHECK(game.game_id() == lan::GAME_ID);
    CHECK_FALSE(game.telling_wormnet());
    CHECK_FALSE(game.proxy_lost());
    // Everyone was told as it opened.
    const lan::Game record{
        .name = "Garden", .host = "Ola", .password = true, .joinable = true, .port = hosting.game_port};
    CHECK(hosting.next_announced() == record);

    // A list that asks the game's own port for the local network's games.
    GameList list({.host = {},
                   .name = "Skipper",
                   .local_query = Endpoint{.address = wh::network::LOOPBACK, .port = hosting.answer_port}});
    REQUIRE(hosting.run(game, [&] {
        list.update(hosting.now);
        return !list.games().empty();
    }));
    const ListedGame found{.name = "Garden",
                           .host = "Ola",
                           .channel = "",
                           .topic = "",
                           .country = "",
                           .password = true,
                           .local_network = true,
                           .address = std::string(THIS_MACHINE),
                           .port = hosting.game_port,
                           .id = 0};
    CHECK(list.games() == std::vector<ListedGame>{found});

    // Nobody else was asked anything.
    CHECK(hosting.wormnet.logins == 0);
    CHECK(hosting.proxy.hosts == 0);
}

TEST_CASE("a player who connects to the game's port is handed over, and the bytes go both ways", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.local_game(), hosting.now);
    CHECK_FALSE(game.take_player().has_value());
    CHECK(game.port() == hosting.game_port);

    TcpStream player(std::string(THIS_MACHINE), hosting.game_port);
    TcpStream seat = next_player(hosting, game, player);
    CHECK(seat.state() == StreamState::OPEN);

    player.send(bytes_of("let me in"));
    CHECK(receive(hosting, game, player, seat, 9) == bytes_of("let me in"));
    seat.send(bytes_of("welcome"));
    CHECK(receive(hosting, game, seat, player, 7) == bytes_of("welcome"));
    CHECK_FALSE(game.take_player().has_value());
}

TEST_CASE("a game is listed under the name it was given and its host's nick", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.local_game();
    // What whoever hosts gives a game with no name typed, at five past nine.
    constexpr std::int32_t HOUR = 9;
    constexpr std::int32_t MINUTE = 5;
    options.name = lan::default_game_name(wh::protocol::wormnet::irc::nick_from("Ola the 1st"), HOUR, MINUTE);
    options.player = "Ola the 1st";
    const HostedGame game(options, hosting.now);

    const lan::Game record = hosting.next_announced();
    CHECK(record.name == "Olathe1st 09:05");
    CHECK(record.host == "Olathe1st");
}

TEST_CASE("a game on WormNET gets its port at the proxy, is listed at it, and opens", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.wormnet_game();
    // "Café & roll": the name goes in WormNET's letters, as Game.asp takes them.
    options.name = "Caf\xC3\xA9 & roll";
    options.password = true;
    HostedGame game(options, hosting.now);

    CHECK(game.status() == HostedStatus::REACHING_PROXY);
    CHECK(game.game_id().empty());
    // Whoever finds the game's port before the game is open waits there.
    TcpStream eager(std::string(THIS_MACHINE), hosting.game_port);
    REQUIRE(until([&] { return eager.update() == StreamState::OPEN; }));
    CHECK_FALSE(game.take_player().has_value());

    REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::LISTING; }));
    CHECK(hosting.proxy.hosts == 1);
    CHECK(game.game_id().empty());
    CHECK_FALSE(game.take_player().has_value());

    REQUIRE(hosting.open(game));
    CHECK(game.take_player().has_value());
    CHECK(game.error() == HostedError::NONE);
    CHECK(game.game_id() == GAME_ID);
    CHECK(game.proxy_port() == hosting.proxy.game_port());
    CHECK(game.wormnet_joined_channel());
    CHECK_FALSE(game.proxy_lost());
    CHECK_FALSE(game.telling_wormnet());
    CHECK(hosting.wormnet.logins == 1);
    CHECK(hosting.wormnet.channel_schemes_asked == 1);
    CHECK(hosting.wormnet.chat_connections == 1);
    // Flush the closing IRC QUIT line.
    REQUIRE(hosting.run(game, [&] {
        return std::ranges::contains(hosting.wormnet.chat_lines, "QUIT :Hosting a game: Caf\xE9 & roll");
    }));
    CHECK(std::ranges::contains(hosting.wormnet.chat_lines, "JOIN #AnythingGoes"));
    // The address is the proxy's, with the game's port there, and none of
    // this machine's is.
    CHECK(game.listed_address().empty());
    CHECK(hosting.wormnet.game_asked == std::vector<std::string>{std::format(
                                            "Cmd=Create&Name=Caf\xE9\xA0%11\xA0roll&HostIP=127.0.0.1:{}&Nick=Ola&Pwd=1"
                                            "&Chan=AnythingGoes&Loc=49&Type=1686568960",
                                            hosting.proxy.game_port())});
    // The local network is told once the game is open, not before.
    CHECK(hosting.next_announced().joinable);
    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a game on WormNET hosted directly asks no proxy, is listed at its address and its own port, and opens",
          "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.direct_game("192.0.2.7"), hosting.now);
    CHECK(game.status() == HostedStatus::LISTING);
    CHECK(game.listed_address() == "192.0.2.7");

    REQUIRE(hosting.open(game));
    CHECK(game.error() == HostedError::NONE);
    CHECK(game.game_id() == GAME_ID);
    CHECK(hosting.proxy.hosts == 0);
    CHECK_FALSE(game.proxy_lost());
    CHECK(hosting.wormnet.game_asked ==
          std::vector<std::string>{std::format("Cmd=Create&Name=Garden&HostIP=192.0.2.7:{}&Nick=Ola"
                                               "&Chan=AnythingGoes&Loc=49&Type=1686568960",
                                               hosting.game_port)});
    CHECK_FALSE(game.proxy_port().has_value());
    CHECK(game.wormnet_joined_channel());

    // A player comes straight to the game's port.
    TcpStream player(std::string(THIS_MACHINE), hosting.game_port);
    const HostedPlayer taken = next_player(hosting, game, [&player] { player.update(); });
    CHECK(taken.address == wh::network::LOOPBACK);
    CHECK(hosting.next_announced().joinable);
}

TEST_CASE(
    "a game hosted directly with no address is listed at this machine's on its connection to WormNET, and "
    "127.0.0.1 is refused as WA.exe refuses it",
    "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.direct_game(""), hosting.now);
    CHECK(game.listed_address().empty());
    REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
    CHECK(game.error() == HostedError::NO_ADDRESS);
    CHECK(game.listed_address() == THIS_MACHINE);
    CHECK(hosting.wormnet.logins == 1);
    CHECK(hosting.wormnet.game_asked.empty());
    CHECK(hosting.proxy.hosts == 0);
    CHECK(refused(hosting.game_port));
}

TEST_CASE("a player comes through the proxy, and one straight to the game's port", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.wormnet_game();
    // The proxy by its name, which is looked up for each player too.
    options.wormnet.value().proxy.value().host = "localhost";
    HostedGame game(options, hosting.now);
    REQUIRE(hosting.open(game));

    TcpStream far(std::string(THIS_MACHINE), hosting.proxy.game_port());
    TcpStream far_seat = next_player(hosting, game, far);
    CHECK(far_seat.state() == StreamState::OPEN);

    far.send(bytes_of("from afar"));
    CHECK(receive(hosting, game, far, far_seat, 9) == bytes_of("from afar"));
    CHECK(hosting.proxy.carried == 1);
    far_seat.send(bytes_of("welcome"));
    CHECK(receive(hosting, game, far_seat, far, 7) == bytes_of("welcome"));

    TcpStream near(std::string(THIS_MACHINE), hosting.game_port);
    TcpStream near_seat = next_player(hosting, game, near);
    near.send(bytes_of("from here"));
    CHECK(receive(hosting, game, near, near_seat, 9) == bytes_of("from here"));

    // A player who leaves ends its connection at the game too.
    far.close();
    REQUIRE(hosting.run(game, [&] {
        far.update();
        return far_seat.update() == StreamState::CLOSED;
    }));
}

TEST_CASE("a player's address is its connection's other end, and this machine for one through the proxy", "[wormnet]") {
    // Both away from 127.0.0.1: the proxy, and a player straight to the
    // game's port, each at another address of this machine.
    constexpr std::uint32_t ELSEWHERE = 0x7F00'0002;
    const std::string elsewhere = wh::network::address_text(ELSEWHERE);
    Hosting hosting;
    FakeWormnat proxy(ELSEWHERE);
    HostedGameOptions options = hosting.wormnet_game();
    options.wormnet.value().proxy = wh::wormnet::WormnatProxy{.host = elsewhere, .port = proxy.port()};
    HostedGame game(options, hosting.now);
    REQUIRE(hosting.run(game, [&] {
        proxy.update();
        return game.status() == HostedStatus::OPEN;
    }));

    namespace native = wh::network::native;
    const wh::network::Socket near(native::open(native::Protocol::TCP));
    REQUIRE(near.open());
    REQUIRE(native::bind(near.handle(), {.address = ELSEWHERE, .port = wh::network::ANY_PORT}));
    REQUIRE(native::connect(near.handle(), {.address = wh::network::LOOPBACK, .port = hosting.game_port}) !=
            native::Outcome::FAILED);
    const HostedPlayer near_seat = next_player(hosting, game, [] {});
    CHECK(near_seat.address == ELSEWHERE);

    TcpStream far(std::string(elsewhere), proxy.game_port());
    const HostedPlayer far_seat = next_player(hosting, game, [&] {
        far.update();
        proxy.update();
    });
    CHECK(far_seat.connection.remote_endpoint().value().address == ELSEWHERE);
    CHECK(far_seat.address == wh::network::LOOPBACK);
}

TEST_CASE("a player who spoke and left before being taken is handed over with what was said", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));

    // The player's words and leaving reach the game while nobody takes them.
    TcpStream far(std::string(THIS_MACHINE), hosting.proxy.game_port());
    REQUIRE(hosting.run(game, [&] {
        far.update();
        return hosting.proxy.carried == 1;
    }));
    far.send(bytes_of("gone again"));
    far.close();
    REQUIRE(hosting.run(game, [&] { return far.update() == StreamState::CLOSED; }));
    hosting.run_on(game);

    std::optional<HostedPlayer> seat = game.take_player();
    REQUIRE(seat.has_value());
    std::vector<std::uint8_t> said;
    REQUIRE(hosting.run(game, [&] {
        const StreamState state = seat.value().connection.update();
        const std::vector<std::uint8_t> more = seat.value().connection.take_received();
        said.insert(said.end(), more.begin(), more.end());
        return state == StreamState::CLOSED;
    }));
    CHECK(said == bytes_of("gone again"));
}

TEST_CASE("players the proxy tells of and nobody carries are no players, and hold no seats", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));

    // As many as a game seats, at a port nobody listens on.
    const std::uint16_t nobody = wh::test::free_port();
    for (int player = 0; player < SEATS; ++player) {
        hosting.proxy.tell_of(nobody);
    }
    hosting.run_on(game);
    // The game's connections were refused by the time one made now is.
    CHECK(refused(nobody));
    hosting.run_on(game);
    CHECK_FALSE(game.take_player().has_value());
    CHECK(game.status() == HostedStatus::OPEN);

    TcpStream player(std::string(THIS_MACHINE), hosting.proxy.game_port());
    CHECK(next_player(hosting, game, player).state() == StreamState::OPEN);
}

TEST_CASE("no more players are on their way through the proxy than a game seats", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));

    // The proxy tells of them all at once, and the game takes none meanwhile.
    std::vector<TcpStream> players;
    players.reserve(std::size_t{SEATS + MORE});
    join_through_proxy(hosting, players, SEATS + MORE);
    hosting.run_on(game);
    CHECK(hosting.proxy.carried == SEATS);
    CHECK(take_players(game) == SEATS);
}

TEST_CASE("players through the proxy who wait to be taken hold the game's seats", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));

    // A game's seats fill with players the game does not take yet.
    std::vector<TcpStream> players;
    players.reserve(std::size_t{SEATS + MORE + 1});
    join_through_proxy(hosting, players, SEATS);
    REQUIRE(hosting.run(game, [&] { return hosting.proxy.carried == SEATS; }));
    hosting.run_on(game);

    // More the proxy tells of then are not connected to.
    join_through_proxy(hosting, players, MORE);
    hosting.run_on(game);
    CHECK(hosting.proxy.carried == SEATS);

    // Once the game took the ones who waited, the next comes in.
    CHECK(take_players(game) == SEATS);
    join_through_proxy(hosting, players, 1);
    REQUIRE(hosting.run(game, [&] { return hosting.proxy.carried == SEATS + 1; }));
    hosting.run_on(game);
    CHECK(take_players(game) == 1);
}

TEST_CASE("a proxy that is not there, gives no port or says nothing opens no game", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.wormnet_game();

    SECTION("nobody listens at the proxy's port") {
        options.wormnet.value().proxy.value().port = wh::test::free_port();
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::PROXY_UNREACHABLE);
        CHECK(let_go_of(hosting.game_port));
    }

    SECTION("the proxy has no name") {
        options.wormnet.value().proxy.value().host.clear();
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::PROXY_UNREACHABLE);
    }

    SECTION("the proxy gives the game no port") {
        hosting.proxy.first_word = std::uint16_t{0};
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::PROXY_REFUSED);
    }

    SECTION("the proxy hangs up before the port came") {
        hosting.proxy.silent = true;
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return hosting.proxy.hosts == 1; }));
        hosting.proxy.hang_up();
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::PROXY_UNREACHABLE);
    }

    SECTION("the proxy says nothing for half a minute") {
        hosting.proxy.silent = true;
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return hosting.proxy.hosts == 1; }));
        hosting.now = wh::wormnet::PROXY_PORT_LIMIT - 1;
        hosting.run_on(game);
        CHECK(game.status() == HostedStatus::REACHING_PROXY);
        hosting.now = wh::wormnet::PROXY_PORT_LIMIT;
        game.update(hosting.now);
        CHECK(game.status() == HostedStatus::FAILED);
        CHECK(game.error() == HostedError::PROXY_TIMED_OUT);
    }

    // WormNET was never asked, and the local network never told.
    CHECK(hosting.wormnet.logins == 0);
    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a proxy lost while the game is being listed opens no game, and takes it off the list", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    // The server was asked to list the game, and its answer is not read yet.
    REQUIRE(until([&] {
        hosting.wormnet.update();
        hosting.proxy.update();
        if (!hosting.wormnet.game_asked.empty()) {
            return true;
        }
        game.update(hosting.now);
        return false;
    }));
    CHECK(game.status() == HostedStatus::LISTING);

    hosting.proxy.hang_up();
    REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
    CHECK(game.error() == HostedError::PROXY_UNREACHABLE);
    CHECK(game.telling_wormnet());

    REQUIRE(hosting.run(game, [&] { return !game.telling_wormnet(); }));
    REQUIRE(hosting.wormnet.game_asked.size() == 2);
    CHECK(hosting.wormnet.game_asked.back() ==
          std::format("Cmd=Close&GameID={}&Name=Garden&HostID=&GuestID=&GameType=0", GAME_ID));
    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a proxy lost while the game is open leaves the game open to the players who reach it", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));
    TcpStream far(std::string(THIS_MACHINE), hosting.proxy.game_port());
    TcpStream far_seat = next_player(hosting, game, far);

    hosting.proxy.hang_up();
    REQUIRE(hosting.run(game, [&] { return game.proxy_lost(); }));
    CHECK(game.status() == HostedStatus::OPEN);
    CHECK(game.error() == HostedError::NONE);
    CHECK(hosting.wormnet.game_asked.size() == 1);

    // The player who came through the proxy stays, and the game's own port
    // takes players still.
    far.send(bytes_of("still here"));
    CHECK(receive(hosting, game, far, far_seat, 10) == bytes_of("still here"));
    TcpStream near(std::string(THIS_MACHINE), hosting.game_port);
    CHECK(next_player(hosting, game, near).state() == StreamState::OPEN);
}

TEST_CASE("a WormNET that is not there, says no or lists nothing opens no game", "[wormnet]") {
    Hosting hosting;
    HostedGameOptions options = hosting.wormnet_game();

    SECTION("nobody listens at the server's port") {
        options.wormnet.value().port = wh::test::free_port();
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::WORMNET_UNREACHABLE);
        CHECK(game.server_message().empty());
    }

    SECTION("the server refuses the player") {
        hosting.wormnet.login = "HTTP/1.1 200 OK\r\nError: : Come back later\r\n\r\n";
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::WORMNET_REFUSED);
        CHECK(game.server_message() == "Come back later");
        CHECK(hosting.wormnet.game_asked.empty());
    }

    SECTION("the server refuses the game, in its own letters") {
        hosting.wormnet.created =
            "HTTP/1.1 200 OK\r\nError: : Trop de parties cr\xE9\xE9"
            "es\r\n\r\n";
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return game.status() == HostedStatus::FAILED; }));
        CHECK(game.error() == HostedError::WORMNET_REFUSED);
        CHECK(game.server_message() ==
              "Trop de parties cr\xC3\xA9\xC3\xA9"
              "es");
    }

    SECTION("the server gives the game no id for half a minute") {
        hosting.wormnet.created = "HTTP/1.1 200 OK\r\n\r\n";
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.run(game, [&] { return !hosting.wormnet.game_asked.empty() && !game.telling_wormnet(); }));
        hosting.now = wh::protocol::wormnet::CREATE_TIME_LIMIT;
        hosting.run_on(game);
        CHECK(game.status() == HostedStatus::LISTING);
        hosting.now = wh::protocol::wormnet::CREATE_TIME_LIMIT + 1;
        game.update(hosting.now);
        CHECK(game.status() == HostedStatus::FAILED);
        CHECK(game.error() == HostedError::WORMNET_TIMED_OUT);
    }

    // The proxy gave its port, the game's own port is closed again, and the
    // local network was never told.
    CHECK(hosting.proxy.hosts == 1);
    CHECK(let_go_of(hosting.game_port));
    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a port that is taken opens no game, and nobody is asked", "[wormnet]") {
    Hosting hosting;

    SECTION("the game's port") {
        const auto taken =
            wh::network::TcpListener::open({.address = wh::network::LOOPBACK, .port = hosting.game_port});
        REQUIRE(taken.has_value());
        HostedGame game(hosting.wormnet_game(), hosting.now);
        CHECK(game.status() == HostedStatus::FAILED);
        CHECK(game.error() == HostedError::PORT_TAKEN);
        hosting.run_on(game);
    }

    SECTION("the port the local network's lists ask") {
        const auto taken = UdpSocket::open({.address = wh::network::LOOPBACK, .port = hosting.answer_port});
        REQUIRE(taken.has_value());
        HostedGame game(hosting.wormnet_game(), hosting.now);
        CHECK(game.status() == HostedStatus::FAILED);
        CHECK(game.error() == HostedError::LIST_PORT_TAKEN);
        hosting.run_on(game);
        CHECK(refused(hosting.game_port));
    }

    CHECK(hosting.proxy.hosts == 0);
    CHECK(hosting.wormnet.logins == 0);
    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a game that starts takes nobody more, and the lists are told", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    // Not open yet: nothing starts.
    game.start();
    CHECK(game.status() == HostedStatus::REACHING_PROXY);
    REQUIRE(hosting.open(game));
    CHECK(hosting.next_announced().joinable);
    TcpStream early(std::string(THIS_MACHINE), hosting.game_port);
    TcpStream early_seat = next_player(hosting, game, early);

    game.start();
    CHECK(game.status() == HostedStatus::STARTED);
    CHECK(game.game_id() == GAME_ID);
    CHECK(game.telling_wormnet());
    CHECK_FALSE(hosting.next_announced().joinable);

    // WormNET takes the game off its list.
    REQUIRE(hosting.run(game, [&] { return !game.telling_wormnet(); }));
    REQUIRE(hosting.wormnet.game_asked.size() == 2);
    CHECK(hosting.wormnet.game_asked.back() ==
          std::format("Cmd=Close&GameID={}&Name=Garden&HostID=&GuestID=&GameType=0", GAME_ID));

    // The game's port is closed, a player the proxy tells of is not
    // connected to, and a list's query gets no answer.
    CHECK(refused(hosting.game_port));
    TcpStream late(std::string(THIS_MACHINE), hosting.proxy.game_port());
    REQUIRE(hosting.run(game, [&] {
        late.update();
        return hosting.proxy.told == 1;
    }));
    UdpSocket& asking = hosting.announced;
    REQUIRE(asking.send({.address = wh::network::LOOPBACK, .port = hosting.answer_port}, lan::query()));
    hosting.run_on(game);
    CHECK(hosting.proxy.carried == 0);
    CHECK_FALSE(game.take_player().has_value());
    CHECK_FALSE(asking.receive().has_value());

    // The players in the game stay.
    early.send(bytes_of("my turn"));
    CHECK(receive(hosting, game, early, early_seat, 7) == bytes_of("my turn"));
}

TEST_CASE("players who came and were not taken when the game starts are let go", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));

    // One through the proxy and one at the game's port, both connected and
    // waiting to be taken.
    TcpStream far(std::string(THIS_MACHINE), hosting.proxy.game_port());
    TcpStream near(std::string(THIS_MACHINE), hosting.game_port);
    REQUIRE(hosting.run(game, [&] {
        far.update();
        return near.update() == StreamState::OPEN && hosting.proxy.carried == 1;
    }));
    hosting.run_on(game);

    game.start();
    CHECK(let_go(hosting, game, far));
    CHECK(let_go(hosting, game, near));
    CHECK_FALSE(game.take_player().has_value());
}

TEST_CASE("a game its host leaves closes its ports, and WormNET takes it off the list", "[wormnet]") {
    Hosting hosting;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));
    CHECK(hosting.next_announced().joinable);

    game.close();
    CHECK(game.status() == HostedStatus::CLOSED);
    CHECK(game.game_id().empty());
    CHECK_FALSE(game.take_player().has_value());
    CHECK(game.telling_wormnet());
    REQUIRE(hosting.run(game, [&] { return !game.telling_wormnet(); }));
    REQUIRE(hosting.wormnet.game_asked.size() == 2);
    CHECK(hosting.wormnet.game_asked.back() ==
          std::format("Cmd=Close&GameID={}&Name=Garden&HostID=&GuestID=&GameType=0", GAME_ID));

    CHECK(refused(hosting.game_port));
    // Its ports are free for the next game.
    HostedGame next(hosting.local_game(), hosting.now);
    CHECK(next.status() == HostedStatus::OPEN);

    // Closed, it stays closed.
    game.start();
    game.close();
    hosting.run_on(game);
    CHECK(game.status() == HostedStatus::CLOSED);
    CHECK(hosting.wormnet.game_asked.size() == 2);
}

TEST_CASE("a game left before it opened is listed nowhere", "[wormnet]") {
    Hosting hosting;

    SECTION("while the proxy is asked: WormNET never hears of it") {
        HostedGame game(hosting.wormnet_game(), hosting.now);
        game.close();
        hosting.run_on(game);
        CHECK(game.status() == HostedStatus::CLOSED);
        CHECK(hosting.wormnet.logins == 0);
    }

    SECTION("while WormNET lists it: it is taken off once its id is known") {
        HostedGame game(hosting.wormnet_game(), hosting.now);
        REQUIRE(until([&] {
            hosting.wormnet.update();
            hosting.proxy.update();
            if (!hosting.wormnet.game_asked.empty()) {
                return true;
            }
            game.update(hosting.now);
            return false;
        }));
        game.close();
        CHECK(game.status() == HostedStatus::CLOSED);
        REQUIRE(hosting.run(game, [&] { return hosting.wormnet.game_asked.size() == 2; }));
        CHECK(hosting.wormnet.game_asked.back() ==
              std::format("Cmd=Close&GameID={}&Name=Garden&HostID=&GuestID=&GameType=0", GAME_ID));
    }

    CHECK_FALSE(hosting.announced.receive().has_value());
}

TEST_CASE("a taken IRC nick is retried and reflected in the hosted game", "[wormnet]") {
    Hosting hosting;
    bool refused_once = false;
    hosting.wormnet.chat = [&](std::string_view line) -> std::string {
        if (line == "NICK Ola" && !refused_once) {
            refused_once = true;
            return ":s 433 * Ola :Nickname is already in use\r\n";
        }
        if (line == "NICK Ola1") {
            return ":s 001 Ola1 :Welcome\r\n";
        }
        if (line.starts_with("JOIN ")) {
            return std::format(":Ola1!Username@127.0.0.1 JOIN :{}\r\n", line.substr(5));
        }
        return {};
    };
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));
    CHECK(game.nick() == "Ola1");
    CHECK(game.wormnet_joined_channel());
    CHECK(hosting.wormnet.game_asked.front().contains("&Nick=Ola1&"));
}

TEST_CASE("a WormNET game still lists when IRC hangs up, and reports it did not join the channel", "[wormnet]") {
    Hosting hosting;
    hosting.wormnet.chat_hangs_up = true;
    HostedGame game(hosting.wormnet_game(), hosting.now);
    REQUIRE(hosting.open(game));
    CHECK_FALSE(game.wormnet_joined_channel());
    CHECK(game.game_id() == GAME_ID);
    CHECK(hosting.wormnet.game_asked.size() == 1);
}

TEST_CASE("a hosted WormNET game carries the host's country flag and code", "[wormnet]") {
    SECTION("classic flag country") {
        Hosting hosting;
        std::string user_line;
        hosting.wormnet.chat = [&](std::string_view line) -> std::string {
            if (line.starts_with("USER ")) {
                user_line = std::string(line);
                return ":s 001 Ola :Welcome\r\n";
            }
            if (line.starts_with("JOIN ")) {
                return std::format(":Ola!Username@127.0.0.1 JOIN :{}\r\n", line.substr(5));
            }
            return {};
        };
        HostedGameOptions options = hosting.wormnet_game();
        options.wormnet.value().country = "pl";
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.open(game));
        CHECK(hosting.wormnet.game_asked.front().ends_with("&Loc=37&Type=1686588496"));
        CHECK(user_line == "USER Username hostname servername :37 0 PL 3.8.1 (Steam)");
    }

    SECTION("extended flag country") {
        Hosting hosting;
        std::string user_line;
        hosting.wormnet.chat = [&](std::string_view line) -> std::string {
            if (line.starts_with("USER ")) {
                user_line = std::string(line);
                return ":s 001 Ola :Welcome\r\n";
            }
            if (line.starts_with("JOIN ")) {
                return std::format(":Ola!Username@127.0.0.1 JOIN :{}\r\n", line.substr(5));
            }
            return {};
        };
        HostedGameOptions options = hosting.wormnet_game();
        options.wormnet.value().country = "SK";
        HostedGame game(options, hosting.now);
        REQUIRE(hosting.open(game));
        CHECK(hosting.wormnet.game_asked.front().ends_with("&Loc=49&Type=1686588243"));
        CHECK(user_line == "USER Username hostname servername :49 0 SK 3.8.1 (Steam)");
    }
}

TEST_CASE("HostedGame::opening and is_opening hold only while reaching the proxy or listing", "[wormnet]") {
    CHECK(wh::wormnet::is_opening(HostedStatus::REACHING_PROXY));
    CHECK(wh::wormnet::is_opening(HostedStatus::LISTING));
    CHECK_FALSE(wh::wormnet::is_opening(HostedStatus::OPEN));
    CHECK_FALSE(wh::wormnet::is_opening(HostedStatus::STARTED));
    CHECK_FALSE(wh::wormnet::is_opening(HostedStatus::FAILED));
    CHECK_FALSE(wh::wormnet::is_opening(HostedStatus::CLOSED));

    Hosting hosting;
    {
        const HostedGame local(hosting.local_game(), hosting.now);
        CHECK_FALSE(local.opening());
    }

    hosting.proxy.silent = true;
    HostedGame wormnet(hosting.wormnet_game(), hosting.now);
    CHECK(wormnet.opening());
    REQUIRE(hosting.run(wormnet, [&] { return hosting.proxy.hosts == 1; }));
    CHECK(wormnet.opening());

    hosting.proxy.silent = false;
    hosting.proxy.tell_of(hosting.proxy.game_port());
    REQUIRE(hosting.open(wormnet));
    CHECK_FALSE(wormnet.opening());
}
