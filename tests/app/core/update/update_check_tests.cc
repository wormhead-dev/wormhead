// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/release_json.hh>
#include <update/update_check.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <chrono>
#include <cstdint>
#include <format>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using wh::app::check_release;
using wh::app::json_top_level_string;
using wh::app::latest_release_tag;
using wh::app::newer_release;
using wh::app::release_version;
using wh::app::ReleaseVersion;
using wh::app::UpdateCheck;
using wh::app::UpdateOutcome;
using wh::network::TcpListener;
using wh::network::TcpStream;

TEST_CASE("a release tag reads as three numbers, with or without a leading v", "[app]") {
    CHECK(release_version("0.2.1") == ReleaseVersion{.major = "0", .minor = "2", .patch = "1"});
    CHECK(release_version("v1.10.0") == ReleaseVersion{.major = "1", .minor = "10", .patch = "0"});
    CHECK(release_version("0.0.0") == ReleaseVersion{.major = "0", .minor = "0", .patch = "0"});
    CHECK(release_version("123456789012345678901234567890.1.2") ==
          ReleaseVersion{.major = "123456789012345678901234567890", .minor = "1", .patch = "2"});

    const char* tag = GENERATE("", "v", "V2.0.3", "0.2", "0.2.1.0", "0.2.x", "v0.2.1-rc1", "0.2.*", "-1.2.3", "1..2",
                               "1.2.", "00.2.1", "0.02.1", "0.2.01", "1.02.3", "01.2.3");
    CAPTURE(tag);
    CHECK_FALSE(release_version(tag));
}

TEST_CASE("a release is newer only when its numbers are, in order", "[app]") {
    CHECK(newer_release("0.2.0", "0.2.1"));
    CHECK(newer_release("0.2.0", "v0.3.0"));
    CHECK(newer_release("0.2.9", "0.10.0"));
    CHECK(newer_release("0.9.9", "1.0.0"));
    CHECK(newer_release("0.0.0", "0.2.0"));
    // Components compare as numbers, however long.
    CHECK(newer_release("0.999999999999999999999999.0", "0.1000000000000000000000000.0"));
    CHECK(newer_release("1.0.0", "10.0.0"));
    CHECK_FALSE(newer_release("0.2.0", "0.2.0"));
    CHECK_FALSE(newer_release("0.0.0", "0.0.0"));
    CHECK_FALSE(newer_release("0.2.1", "0.2.0"));
    CHECK_FALSE(newer_release("10.0.0", "9.0.0"));
    CHECK_FALSE(newer_release("not a version", "0.3.0"));
    CHECK_FALSE(newer_release("0.2.0", "not a version"));
}

TEST_CASE("GitHub's latest-release answer names the top-level release tag", "[app]") {
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","name":"0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({ "tag_name" : "v0.3.0" })") == "0.3.0");
    CHECK(latest_release_tag(R"({"name":"x","nested":{"tag_name":"v1.2.3"},"tag_name":"v0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag\u005fname":"v0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","array":[{"tag_name":"v9.9.9"},null,true,-1.5e2]})") == "0.3.0");
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","text":"\u0141"})") == "0.3.0");

    CHECK_FALSE(latest_release_tag(R"({"name":"x"})"));
    CHECK_FALSE(latest_release_tag(R"({"name":"x","nested":{"tag_name":"v1.2.3"}})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"nightly"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"0.3.0"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"V0.3.0"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":42})"));
    CHECK_FALSE(latest_release_tag(R"([{"tag_name":"v0.3.0"}])"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0"} trailing)"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0")"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"v0.3.0","x":01})"));
    CHECK_FALSE(latest_release_tag("{"));
}

TEST_CASE("the release JSON parser reads a complete object and nothing else", "[app]") {
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0"})", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string(R"({"name":"a"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3"})", "tag_name") == "v0.3");
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":"\q"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":"\u00zz"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","bad":-})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","x":1.})", "tag_name") == std::nullopt);
    // A duplicate top-level tag_name is ambiguous, even when one is no string.
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","tag_name":"v0.4.0"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","tag_name":null})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":null,"tag_name":"v0.3.0"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"other":"a","other":"b"})", "tag_name") == std::nullopt);
    // UTF-8 is validated, and escaped surrogate pairs become one code point.
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xC3\xA9\"}", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xC0\xAF\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xED\xA0\x80\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string("{\"tag_name\":\"v0.3.0\",\"text\":\"\xFF\"}", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D\uDE00"})", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uDE00"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"v0.3.0","text":"\uD83D\u0041"})", "tag_name") == std::nullopt);
    CHECK(json_top_level_string(R"({"tag_name":"\uD83D\uDE00"})", "tag_name") == "\xF0\x9F\x98\x80");
    // A byte order mark before the document is passed over.
    CHECK(json_top_level_string("\xEF\xBB\xBF{\"tag_name\":\"v0.3.0\"}", "tag_name") == "v0.3.0");
    CHECK(json_top_level_string("\xEF\xBB\xBF", "tag_name") == std::nullopt);
}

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

TEST_CASE("the release check asks GitHub's answer for a newer release", "[app]") {
    const UpdateOutcome outcome = check_against(http_answer("200 OK", R"({"tag_name":"v0.3.0"})"));
    CHECK(outcome == UpdateOutcome{.available = true, .latest = "0.3.0"});
    CHECK(outcome.error.empty());
}

TEST_CASE("the release check finds no update when GitHub names this release or an older one", "[app]") {
    CHECK(check_against(http_answer("200 OK", R"({"tag_name":"v0.2.0"})")) == UpdateOutcome{});
    CHECK(check_against(http_answer("200 OK", R"({"tag_name":"v0.1.1"})")) == UpdateOutcome{});
}

TEST_CASE("the release check follows a redirect and refuses one outside its protocol", "[app]") {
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

TEST_CASE("the release check keeps production on HTTPS and reads a bounded answer", "[app]") {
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

TEST_CASE("the release check says why it couldn't tell", "[app]") {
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

TEST_CASE("a release check with no URL asks nobody", "[app]") {
    UpdateCheck check;
    check.start("", "0.2.0");
    CHECK_FALSE(check.follow());
}

TEST_CASE("destroying a release check stops a stalled read without waiting for its timeout", "[app]") {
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
