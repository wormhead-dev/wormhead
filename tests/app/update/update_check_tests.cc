// SPDX-License-Identifier: GPL-3.0-or-later
#include <release_check.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>
#include <wh/update/update_check.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::network::TcpListener;
using wh::network::TcpStream;
using wh::update::check_release;
using wh::update::UpdateCheck;
using wh::update::UpdateOutcome;

namespace {

// A loopback answer to one release check, which the check's own thread asks
// for while the test answers it as a server would.
std::vector<std::uint8_t> bytes(std::string_view text) {
    std::vector<std::uint8_t> out;
    out.reserve(text.size());
    for (const char c : text) {
        out.push_back(static_cast<std::uint8_t>(c));
    }
    return out;
}

std::string http_answer(std::string_view status, std::string_view body) {
    return std::format("HTTP/1.1 {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", status, body.size(), body);
}

UpdateOutcome check_against_many(std::vector<std::string> responses, std::vector<std::string> wanted_requests = {}) {
    auto opened = TcpListener::open({.address = wh::network::LOOPBACK, .port = wh::network::ANY_PORT});
    REQUIRE(opened.has_value());
    const auto at = opened->local_endpoint();
    REQUIRE(at.has_value());
    const std::uint16_t listener_port = at.value().port;
    for (std::string& response : responses) {
        const std::string port = std::to_string(listener_port);
        for (std::size_t found = response.find("{port}"); found != std::string::npos;
             found = response.find("{port}", found + port.size())) {
            response.replace(found, 6, port);
        }
    }

    UpdateCheck check;
    check.start(std::format("http://127.0.0.1:{}/releases/latest", listener_port), "0.2.0");

    std::optional<TcpStream> server;
    std::string request;
    std::size_t answered = 0;
    std::optional<UpdateOutcome> outcome;
    REQUIRE(wh::test::until([&] {
        if (!server && answered < responses.size()) {
            server = opened->accept();
        }
        if (server) {
            server->update();
            for (const std::uint8_t byte : server->take_received()) {
                request.push_back(static_cast<char>(byte));
            }
            if (request.find("\r\n\r\n") != std::string::npos) {
                const bool wanted = answered >= wanted_requests.size() || wanted_requests[answered].empty() ||
                                    request.find(wanted_requests[answered]) != std::string::npos;
                const std::string wrong = http_answer("404 Not Found", R"({"message":"Not Found"})");
                const std::vector<std::uint8_t> answer = bytes(wanted ? responses[answered] : wrong);
                server->send(answer);
                server->close();
                ++answered;
                request.clear();
            }
            if (server->state() == wh::network::StreamState::CLOSED) {
                server.reset();
            }
        }
        outcome = check.follow();
        return outcome.has_value();
    }));
    return outcome.value();
}

UpdateOutcome check_against(std::string response) { return check_against_many({std::move(response)}); }

}  // namespace

TEST_CASE("the release check asks GitHub's answer for a newer release", "[update]") {
    const UpdateOutcome outcome = check_against(http_answer("200 OK", R"({"tag_name":"v0.3.0"})"));
    CHECK(outcome == UpdateOutcome{.available = true, .latest = "0.3.0"});
    CHECK(outcome.error.empty());
}

TEST_CASE("the release check finds no update when GitHub names this release or an older one", "[update]") {
    CHECK(check_against(http_answer("200 OK", R"({"tag_name":"v0.2.0"})")) == UpdateOutcome{});
    CHECK(check_against(http_answer("200 OK", R"({"tag_name":"v0.1.1"})")) == UpdateOutcome{});
}

TEST_CASE("the release check follows a redirect and refuses one outside its protocol", "[update]") {
    const UpdateOutcome redirected =
        check_against_many({"HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1:{port}/other\r\nContent-Length: 0\r\n"
                            "Connection: close\r\n\r\n",
                            http_answer("200 OK", R"({"tag_name":"v0.3.0"})")});
    CHECK(redirected == UpdateOutcome{.available = true, .latest = "0.3.0"});

    // A query-only Location replaces the query and keeps the path.
    const UpdateOutcome query_only =
        check_against_many({"HTTP/1.1 302 Found\r\nLocation: ?x=1\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                            http_answer("200 OK", R"({"tag_name":"v0.3.0"})")},
                           {"", "GET /releases/latest?x=1 HTTP/1.1"});
    CHECK(query_only == UpdateOutcome{.available = true, .latest = "0.3.0"});

    const UpdateOutcome to_https =
        check_against_many({"HTTP/1.1 302 Found\r\nLocation: https://example.com/releases\r\nContent-Length: 0\r\n"
                            "Connection: close\r\n\r\n",
                            http_answer("200 OK", R"({"tag_name":"v0.3.0"})")});
    CHECK_FALSE(to_https.available);
    CHECK(to_https.error.find("loopback") != std::string::npos);

    const UpdateOutcome to_other_host =
        check_against_many({"HTTP/1.1 302 Found\r\nLocation: http://example.com/releases\r\nContent-Length: 0\r\n"
                            "Connection: close\r\n\r\n",
                            http_answer("200 OK", R"({"tag_name":"v0.3.0"})")});
    CHECK_FALSE(to_other_host.available);
    CHECK(to_other_host.error.find("loopback") != std::string::npos);

    const UpdateOutcome userinfo =
        check_against_many({"HTTP/1.1 302 Found\r\nLocation: http://127.0.0.1@example.com/releases\r\n"
                            "Content-Length: 0\r\nConnection: close\r\n\r\n",
                            http_answer("200 OK", R"({"tag_name":"v0.3.0"})")});
    CHECK_FALSE(userinfo.available);
    CHECK_FALSE(userinfo.error.empty());
}

TEST_CASE("the release check keeps production on HTTPS and reads a bounded answer", "[update]") {
    const UpdateOutcome insecure = check_release("http://example.com/releases/latest", "0.2.0");
    CHECK_FALSE(insecure.available);
    CHECK(insecure.error.find("HTTPS") != std::string::npos);

    const UpdateOutcome fake_loopback = check_release("http://127.0.0.1.example.com/releases/latest", "0.2.0");
    CHECK_FALSE(fake_loopback.available);
    CHECK(fake_loopback.error.find("HTTPS") != std::string::npos);

    const std::string huge(std::size_t{300} * 1024, 'x');
    const UpdateOutcome oversized = check_against(http_answer("200 OK", huge));
    CHECK_FALSE(oversized.available);
    CHECK_FALSE(oversized.error.empty());
}

TEST_CASE("the release check says why it couldn't tell", "[update]") {
    const UpdateOutcome missing = check_against(http_answer("404 Not Found", R"({"message":"Not Found"})"));
    CHECK_FALSE(missing.available);
    CHECK_FALSE(missing.error.empty());

    const UpdateOutcome not_a_release = check_against(http_answer("200 OK", R"({"tag_name":"nightly"})"));
    CHECK_FALSE(not_a_release.available);
    CHECK_FALSE(not_a_release.error.empty());

    std::uint16_t closed_port = 0;
    {
        auto temporary = TcpListener::open({.address = wh::network::LOOPBACK, .port = wh::network::ANY_PORT});
        REQUIRE(temporary.has_value());
        const auto endpoint = temporary->local_endpoint();
        REQUIRE(endpoint.has_value());
        closed_port = endpoint.value().port;
    }
    const UpdateOutcome answered =
        check_release(std::format("http://127.0.0.1:{}/releases/latest", closed_port), "0.2.0");
    CHECK_FALSE(answered.available);
    CHECK_FALSE(answered.error.empty());

    const UpdateOutcome bad_url = check_release("not a url", "0.2.0");
    CHECK_FALSE(bad_url.available);
    CHECK_FALSE(bad_url.error.empty());
}

TEST_CASE("a release check with no URL asks nobody", "[update]") {
    UpdateCheck check;
    check.start("", "0.2.0");
    CHECK_FALSE(check.follow());
}

TEST_CASE("destroying a release check stops a stalled read without waiting for its timeout", "[update]") {
    auto opened = TcpListener::open({.address = wh::network::LOOPBACK, .port = wh::network::ANY_PORT});
    REQUIRE(opened.has_value());
    const auto at = opened->local_endpoint();
    REQUIRE(at.has_value());

    const std::uint16_t listener_port = at.value().port;
    auto check = std::make_unique<UpdateCheck>();
    check->start(std::format("http://127.0.0.1:{}/releases/latest", listener_port), "0.2.0");

    std::optional<TcpStream> server;
    REQUIRE(wh::test::until([&] {
        if (!server) {
            server = opened->accept();
        }
        return server.has_value() && server->state() == wh::network::StreamState::OPEN;
    }));

    const auto before = std::chrono::steady_clock::now();
    check.reset();
    const auto waited = std::chrono::steady_clock::now() - before;
    CHECK(waited < std::chrono::seconds(3));
    // Cancellation aborted the transfer and closed the stalled connection.
    REQUIRE(wh::test::until([&] {
        server->update();
        return server->state() != wh::network::StreamState::OPEN;
    }));
}
