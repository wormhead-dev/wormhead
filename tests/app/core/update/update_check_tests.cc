// SPDX-License-Identifier: GPL-3.0-or-later
#include <update/update_check.hh>

#include <wh/network/endpoint.hh>
#include <wh/network/tcp_listener.hh>
#include <wh/network/tcp_stream.hh>

#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <cstdint>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

using wh::app::check_release;
using wh::app::latest_release_tag;
using wh::app::newer_release;
using wh::app::release_version;
using wh::app::ReleaseVersion;
using wh::app::UpdateCheck;
using wh::app::UpdateOutcome;
using wh::network::TcpListener;
using wh::network::TcpStream;

TEST_CASE("a release tag reads as three numbers, with or without a leading v", "[app]") {
    CHECK(release_version("0.2.1") == ReleaseVersion{.major = 0, .minor = 2, .patch = 1});
    CHECK(release_version("v1.10.0") == ReleaseVersion{.major = 1, .minor = 10, .patch = 0});
    CHECK(release_version("V2.0.3") == ReleaseVersion{.major = 2, .minor = 0, .patch = 3});

    const char* tag = GENERATE("", "v", "0.2", "0.2.1.0", "0.2.x", "v0.2.1-rc1", "0.2.*", "-1.2.3", "1.2.1234567890",
                               "1..2", "1.2.");
    CAPTURE(tag);
    CHECK_FALSE(release_version(tag));
}

TEST_CASE("a release is newer only when its numbers are, in order", "[app]") {
    CHECK(newer_release("0.2.0", "0.2.1"));
    CHECK(newer_release("0.2.0", "v0.3.0"));
    CHECK(newer_release("0.2.9", "0.10.0"));
    CHECK(newer_release("0.9.9", "1.0.0"));
    CHECK_FALSE(newer_release("0.2.0", "0.2.0"));
    CHECK_FALSE(newer_release("0.2.1", "0.2.0"));
    CHECK_FALSE(newer_release("not a version", "0.3.0"));
    CHECK_FALSE(newer_release("0.2.0", "not a version"));
}

TEST_CASE("GitHub's latest-release answer names the release tag", "[app]") {
    CHECK(latest_release_tag(R"({"tag_name":"v0.3.0","name":"0.3.0"})") == "0.3.0");
    CHECK(latest_release_tag(R"({ "tag_name" : "0.3.0" })") == "0.3.0");
    CHECK(latest_release_tag(R"({"name":"x","nested":{"tag_name":"v1.2.3"}})") == "1.2.3");
    CHECK_FALSE(latest_release_tag(R"({"name":"x"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":"nightly"})"));
    CHECK_FALSE(latest_release_tag(R"({"tag_name":42})"));
    CHECK_FALSE(latest_release_tag("{"));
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

UpdateOutcome check_against(std::string_view response) {
    auto opened = TcpListener::open({.address = wh::network::LOOPBACK, .port = wh::network::ANY_PORT});
    REQUIRE(opened.has_value());
    const auto at = opened->local_endpoint();
    REQUIRE(at.has_value());

    UpdateCheck check;
    check.start(std::format("http://127.0.0.1:{}/releases/latest", at->port), "0.2.0");

    std::optional<TcpStream> server;
    std::string request;
    bool answered = false;
    std::optional<UpdateOutcome> outcome;
    REQUIRE(wh::test::until([&] {
        if (!server) {
            server = opened->accept();
        }
        if (server) {
            server->update();
            for (const std::uint8_t byte : server->take_received()) {
                request.push_back(static_cast<char>(byte));
            }
            if (!answered && request.find("\r\n\r\n") != std::string::npos) {
                const std::vector<std::uint8_t> answer = bytes(response);
                server->send(answer);
                server->close();
                answered = true;
            }
        }
        outcome = check.follow();
        return outcome.has_value();
    }));
    return *outcome;
}

std::string http_answer(std::string_view status, std::string_view body) {
    return std::format("HTTP/1.1 {}\r\nContent-Length: {}\r\nConnection: close\r\n\r\n{}", status, body.size(),
                       body);
}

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

TEST_CASE("the release check says why it couldn't tell", "[app]") {
    const UpdateOutcome missing = check_against(http_answer("404 Not Found", R"({"message":"Not Found"})"));
    CHECK_FALSE(missing.available);
    CHECK_FALSE(missing.error.empty());

    const UpdateOutcome not_a_release = check_against(http_answer("200 OK", R"({"tag_name":"nightly"})"));
    CHECK_FALSE(not_a_release.available);
    CHECK_FALSE(not_a_release.error.empty());

    const UpdateOutcome answered =
        check_release("http://127.0.0.1:1/releases/latest", "0.2.0");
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
