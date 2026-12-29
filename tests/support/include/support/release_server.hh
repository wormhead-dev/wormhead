// SPDX-License-Identifier: GPL-3.0-or-later
// GitHub's stand-in for the release check's tests: an HTTP server on this
// machine that answers each request with the next of the answers a test gave
// it. Header only, for the tests that link wh-app-network.
#pragma once

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <format>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::test {

// A whole HTTP answer: `status` as "200 OK", then `body`.
[[nodiscard]] inline std::string http_answer(std::string_view status, std::string_view body) {
    return std::format("HTTP/1.1 {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", status, body.size(), body);
}

// The answer GitHub gives for its latest release, tagged `tag`.
[[nodiscard]] inline std::string release_answer(std::string_view tag) {
    return http_answer("200 OK", std::format(R"({{"tag_name":"{}"}})", tag));
}

// A redirect to `location`.
[[nodiscard]] inline std::string http_redirect(std::string_view location) {
    return std::format("HTTP/1.1 302 Found\r\nLocation: {}\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                       location);
}

// The server. A test calls update() again and again, as the app's frames
// would, while the check asks from its own thread. A request that finds no
// answer left is kept waiting, which is how a test holds a check up.
class ReleaseServer {
public:
    ReleaseServer() : listener_(listening()) {
        const std::optional<network::Endpoint> at = listener_.local_endpoint();
        REQUIRE(at.has_value());
        port_ = at.value().port;
    }

    [[nodiscard]] std::uint16_t port() const { return port_; }

    // Its latest-release address, with the host as `host` writes it.
    [[nodiscard]] std::string url(std::string_view host = "127.0.0.1") const {
        return std::format("http://{}:{}/releases/latest", host, port_);
    }

    // What the next request without an answer gets. "{port}" in it stands
    // for the server's port. An empty answer hangs up with nothing sent.
    void answer(std::string&& response) {
        constexpr std::string_view PORT = "{port}";
        const std::string port = std::to_string(port_);
        for (std::size_t found = response.find(PORT); found != std::string::npos;
             found = response.find(PORT, found + port.size())) {
            response.replace(found, PORT.size(), port);
        }
        answers_.push_back(std::move(response));
    }

    void update() {
        for (std::optional<network::TcpStream> visitor = listener_.accept(); visitor; visitor = listener_.accept()) {
            visitors_.push_back({.stream = std::move(*visitor)});
        }
        for (Visitor& visitor : visitors_) {
            visitor.stream.update();
            for (const std::uint8_t byte : visitor.stream.take_received()) {
                visitor.request.push_back(static_cast<char>(byte));
            }
            if (visitor.answered || answers_.empty() || !visitor.request.contains("\r\n\r\n")) {
                continue;
            }
            const std::string response = std::move(answers_.front());
            answers_.pop_front();
            std::vector<std::uint8_t> bytes(response.size());
            std::ranges::transform(response, bytes.begin(), [](char c) { return static_cast<std::uint8_t>(c); });
            visitor.stream.send(bytes);
            visitor.stream.close();
            visitor.answered = true;
            requests_.push_back(std::move(visitor.request));
        }
        std::erase_if(visitors_,
                      [](const Visitor& visitor) { return visitor.stream.state() != network::StreamState::OPEN; });
    }

    // The requests answered so far, each from its request line to the end
    // of its headers, in order.
    [[nodiscard]] const std::vector<std::string>& requests() const { return requests_; }

    // How many connections are open with no answer sent.
    [[nodiscard]] std::size_t waiting() const {
        return static_cast<std::size_t>(
            std::ranges::count_if(visitors_, [](const Visitor& visitor) { return !visitor.answered; }));
    }

private:
    struct Visitor {
        network::TcpStream stream;
        std::string request{};
        bool answered = false;
    };

    [[nodiscard]] static network::TcpListener listening() {
        auto opened = network::TcpListener::open({.address = network::LOOPBACK, .port = network::ANY_PORT});
        REQUIRE(opened.has_value());
        return std::move(*opened);
    }

    network::TcpListener listener_;
    std::uint16_t port_ = 0;
    std::deque<std::string> answers_;
    std::vector<Visitor> visitors_;
    std::vector<std::string> requests_;
};

}  // namespace wh::test
