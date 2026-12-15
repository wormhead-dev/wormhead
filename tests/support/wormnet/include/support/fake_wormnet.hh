// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/quick_loopback.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <format>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::test {

inline constexpr std::string_view EMPTY_GAME_LIST = "HTTP/1.1 200 OK\r\n\r\n<GAMELISTSTART>\r\n<GAMELISTEND>\r\n";

// A WormNET of the test's own on this machine: the server's pages and its
// chat server, which answer what the test sets.
class FakeWormnet {
    static network::TcpListener listening() {
        auto listener = network::TcpListener::open({.address = network::LOOPBACK});
        REQUIRE(listener.has_value());
        return std::move(listener).value();
    }

    static std::uint16_t port_of(const network::TcpListener& listener) {
        const std::optional<network::Endpoint> local = listener.local_endpoint();
        REQUIRE(local.has_value());
        return local.value().port;
    }

    // First, as the answers below name their ports.
    network::TcpListener pages_ = listening();
    network::TcpListener chat_ = listening();

public:
    FakeWormnet()
        : login(std::format("HTTP/1.1 200 OK\r\n\r\n<CONNECT 127.0.0.1:{}>", port_of(chat_)))
        , chat([this](std::string_view line) { return chat_answer(line); }) {}

    FakeWormnet(const FakeWormnet&) = delete;
    FakeWormnet(FakeWormnet&&) = delete;
    FakeWormnet& operator=(const FakeWormnet&) = delete;
    FakeWormnet& operator=(FakeWormnet&&) = delete;
    ~FakeWormnet() = default;

    // Where the pages are asked for.
    [[nodiscard]] std::uint16_t port() const { return port_of(pages_); }

    // Login.asp's answer, and GameList.asp's for a channel, by its name
    // without the '#'; a channel with none has no games.
    std::string login;
    std::map<std::string, std::string, std::less<>> game_lists;
    // Game.asp's answer to a Create; a Close and a Failed get an empty page.
    std::string created = "HTTP/1.1 200 OK\r\nSetGameId: : 3410\r\n\r\n";
    // The chat server's answer to a line; by default the welcome after USER
    // and `channels` after "list".
    std::function<std::string(std::string_view)> chat;
    std::string channels =
        ":s 322 Worm #AnythingGoes 27 :00 Open games\r\n"
        ":s 322 Worm #RopersHeaven 11 :01 Ropes only\r\n";
    // Takes what it is asked and answers nothing.
    bool silent = false;
    // The chat server closes the connection at the first line it is sent.
    bool chat_hangs_up = false;

    int logins = 0;
    int channel_schemes_asked = 0;
    int game_lists_asked = 0;
    int chat_connections = 0;
    // What Game.asp was asked, each from its "Cmd=" on.
    std::vector<std::string> game_asked;
    // The lines the chat server was sent.
    std::vector<std::string> chat_lines;

    void update() {
        while (std::optional<network::TcpStream> stream = pages_.accept()) {
            answer_at_once(*stream);
            asking_.push_back({.stream = std::move(stream).value(), .heard = {}, .answered = false});
        }
        while (std::optional<network::TcpStream> stream = chat_.accept()) {
            answer_at_once(*stream);
            ++chat_connections;
            chatting_.push_back({.stream = std::move(stream).value(), .heard = {}, .answered = false});
        }
        for (Visitor& visitor : asking_) {
            hear(visitor);
            if (!visitor.answered && visitor.heard.contains("\r\n\r\n")) {
                visitor.answered = true;
                const std::string page = page_for(visitor.heard);
                if (!silent) {
                    say(visitor, page);
                    visitor.stream.close();
                }
            }
        }
        for (Visitor& visitor : chatting_) {
            hear(visitor);
            for (std::size_t end = visitor.heard.find('\n'); end != std::string::npos; end = visitor.heard.find('\n')) {
                std::string line = visitor.heard.substr(0, end);
                visitor.heard.erase(0, end + 1);
                line.erase(line.find_last_not_of(" \r") + 1);
                chat_lines.push_back(line);
                if (line.starts_with("NICK ")) {
                    chat_nick_ = line.substr(5);
                }
                if (silent) {
                    continue;
                }
                if (chat_hangs_up || line.starts_with("QUIT")) {
                    visitor.stream.close();
                } else {
                    say(visitor, chat(line));
                }
            }
        }
        std::erase_if(asking_, gone);
        std::erase_if(chatting_, gone);
    }

private:
    struct Visitor {
        network::TcpStream stream;
        std::string heard;
        bool answered = false;
    };

    static void hear(Visitor& visitor) {
        visitor.stream.update();
        for (const std::uint8_t byte : visitor.stream.take_received()) {
            visitor.heard.push_back(static_cast<char>(byte));
        }
    }

    static void say(Visitor& visitor, std::string_view text) {
        std::vector<std::uint8_t> bytes(text.size());
        std::ranges::transform(text, bytes.begin(), [](char letter) { return static_cast<std::uint8_t>(letter); });
        visitor.stream.send(bytes);
    }

    static bool gone(const Visitor& visitor) {
        return visitor.stream.state() == network::StreamState::CLOSED ||
               visitor.stream.state() == network::StreamState::FAILED;
    }

    std::string page_for(std::string_view request) {
        static constexpr std::string_view GAME_LIST = "GameList.asp?Channel=";
        static constexpr std::string_view SCHEME = "RequestChannelScheme.asp?Channel=";
        static constexpr std::string_view GAME = "Game.asp?";
        static constexpr std::string_view EMPTY_PAGE = "HTTP/1.1 200 OK\r\n\r\n";
        if (request.contains("Login.asp")) {
            ++logins;
            return login;
        }
        if (request.contains(SCHEME)) {
            ++channel_schemes_asked;
            return std::string(EMPTY_PAGE);
        }
        if (const std::size_t game = request.find(GAME); game != std::string_view::npos) {
            const std::string_view command = request.substr(game + GAME.size());
            game_asked.emplace_back(command.substr(0, command.find(' ')));
            return command.starts_with("Cmd=Create") ? created : std::string(EMPTY_PAGE);
        }
        const std::size_t asked = request.find(GAME_LIST);
        if (asked == std::string_view::npos) {
            return "HTTP/1.1 404 Not Found\r\n\r\n";
        }
        ++game_lists_asked;
        const std::string_view channel = request.substr(asked + GAME_LIST.size());
        const auto listed = game_lists.find(channel.substr(0, channel.find(' ')));
        return listed == game_lists.end() ? std::string(EMPTY_GAME_LIST) : listed->second;
    }

    [[nodiscard]] std::string chat_answer(std::string_view line) const {
        if (line.starts_with("USER")) {
            return std::format(":s 001 {} :Welcome\r\n", chat_nick_);
        }
        if (line == "list") {
            return channels + std::format(":s 323 {} :End of /LIST\r\n", chat_nick_);
        }
        if (line.starts_with("JOIN ")) {
            return std::format(":{}!Username@127.0.0.1 JOIN :{}\r\n", chat_nick_, line.substr(5));
        }
        return {};
    }

    std::string chat_nick_{"Worm"};
    std::vector<Visitor> asking_;
    std::vector<Visitor> chatting_;
};

}  // namespace wh::test
