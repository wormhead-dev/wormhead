// SPDX-License-Identifier: GPL-3.0-or-later
// The one exchange with GitHub, asked of a server on this machine.
#include <release_check.hh>

#include <wh/network/endpoint.hh>
#include <wh/update/update_check.hh>
#include <wh/utils/background.hh>

#include <support/release_server.hh>
#include <support/waiting.hh>

#include <catch2/catch_test_macros.hpp>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

using wh::test::http_answer;
using wh::test::http_redirect;
using wh::test::release_answer;
using wh::test::ReleaseServer;
using wh::update::check_release;
using wh::update::HostLookup;
using wh::update::ReleaseAnswer;
using wh::update::ReleaseCheckOptions;

namespace {

constexpr std::string_view THIS_BUILD = "0.2.0";

using Addresses = std::vector<std::uint32_t>;

// The check's answer for `url`, asked on a thread of its own while `server`
// answers on this one.
ReleaseAnswer asked(ReleaseServer& server, const std::string& url, const ReleaseCheckOptions& options = {},
                    std::string_view current = THIS_BUILD) {
    wh::utils::Background<ReleaseAnswer> check([&] { return check_release(url, current, options); });
    REQUIRE(wh::test::until([&] {
        server.update();
        return check.done();
    }));
    return check.take();
}

ReleaseAnswer newer(std::string_view version) { return std::optional<std::string>(version); }

ReleaseAnswer nothing_newer() { return std::optional<std::string>(); }

// Why the check couldn't tell; empty when it could.
std::string error_of(const ReleaseAnswer& answer) { return answer ? std::string() : answer.error(); }

// A lookup that answers every name at once with `addresses`.
ReleaseCheckOptions looked_up_as(const Addresses& addresses) {
    return {.start_lookup = [addresses](std::string_view) -> HostLookup { return [addresses] { return addresses; }; }};
}

// A lookup that never has its answer.
HostLookup never_done(std::string_view) {
    return [] { return std::optional<Addresses>(); };
}

// Sets a variable of the environment for the checks that follow. An empty
// value is no value: curl reads it as a variable that isn't there.
void set_environment(const char* name, const std::string& value) {
#ifdef _WIN32
    _putenv_s(name, value.c_str());
#else
    // NOLINTNEXTLINE(concurrency-mt-unsafe): no check runs while a test sets it.
    setenv(name, value.c_str(), 1);
#endif
}

}  // namespace

TEST_CASE("the release check names a release newer than this build", "[update]") {
    ReleaseServer server;
    server.answer(release_answer("v0.3.0"));
    CHECK(asked(server, server.url()) == newer("0.3.0"));

    REQUIRE(server.requests().size() == 1);
    const std::string& request = server.requests().front();
    CHECK(request.starts_with("GET /releases/latest HTTP/1.1\r\n"));
    CHECK(request.contains("User-Agent: WORMHEAD\r\n"));
    CHECK(request.contains("Accept: application/vnd.github+json\r\n"));
}

TEST_CASE("the release check finds nothing newer when GitHub names this release or an older one", "[update]") {
    ReleaseServer server;
    server.answer(release_answer("v0.2.0"));
    CHECK(asked(server, server.url()) == nothing_newer());
    server.answer(release_answer("v0.1.1"));
    CHECK(asked(server, server.url()) == nothing_newer());
}

TEST_CASE("the release check follows a redirect to where it leads", "[update]") {
    ReleaseServer server;

    SECTION("to another address of the server") {
        server.answer(http_redirect("http://127.0.0.1:{port}/other"));
        server.answer(release_answer("v0.3.0"));
        CHECK(asked(server, server.url()) == newer("0.3.0"));
        REQUIRE(server.requests().size() == 2);
        CHECK(server.requests().back().starts_with("GET /other HTTP/1.1\r\n"));
    }

    SECTION("a Location that is only a query keeps the path") {
        server.answer(http_redirect("?x=1"));
        server.answer(release_answer("v0.3.0"));
        CHECK(asked(server, server.url()) == newer("0.3.0"));
        REQUIRE(server.requests().size() == 2);
        CHECK(server.requests().back().starts_with("GET /releases/latest?x=1 HTTP/1.1\r\n"));
    }

    SECTION("three in a row") {
        server.answer(http_redirect("/second"));
        server.answer(http_redirect("/third"));
        server.answer(http_redirect("/fourth"));
        server.answer(release_answer("v0.3.0"));
        CHECK(asked(server, server.url()) == newer("0.3.0"));
        CHECK(server.requests().size() == 4);
    }
}

TEST_CASE("the release check refuses a redirect it doesn't trust", "[update]") {
    ReleaseServer server;

    SECTION("a fourth in a row") {
        server.answer(http_redirect("/second"));
        server.answer(http_redirect("/third"));
        server.answer(http_redirect("/fourth"));
        server.answer(http_redirect("/fifth"));
        CHECK(error_of(asked(server, server.url())) == "GitHub redirected too many times");
        CHECK(server.requests().size() == 4);
    }

    SECTION("from this machine to HTTPS elsewhere") {
        server.answer(http_redirect("https://example.com/releases"));
        CHECK(error_of(asked(server, server.url())) == "the redirect leaves HTTPS or this machine");
    }

    SECTION("from this machine to another host") {
        server.answer(http_redirect("http://example.com/releases"));
        CHECK(error_of(asked(server, server.url())) == "the redirect leaves HTTPS or this machine");
    }

    SECTION("with a user's name in front of the host") {
        server.answer(http_redirect("http://127.0.0.1@example.com/releases"));
        CHECK(error_of(asked(server, server.url())) == "the redirect doesn't read");
    }

    SECTION("with no Location") {
        server.answer("HTTP/1.1 302 Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
        CHECK(error_of(asked(server, server.url())) == "GitHub answered 302");
    }

    // Each refusal ends the check: nothing more was asked.
    CHECK(server.waiting() == 0);
}

TEST_CASE("the release check asks only HTTPS, and plain HTTP on this machine alone", "[update]") {
    // Refused before any name is looked up: this lookup would end the test.
    const ReleaseCheckOptions no_lookup{
        .start_lookup = [](std::string_view) -> HostLookup { throw std::logic_error("a name was looked up"); }};
    CHECK(error_of(check_release("http://example.com/releases/latest", THIS_BUILD, no_lookup)) ==
          "the release address isn't HTTPS");
    CHECK(error_of(check_release("http://127.0.0.1.example.com/releases/latest", THIS_BUILD, no_lookup)) ==
          "the release address isn't HTTPS");
    CHECK(error_of(check_release("not a url", THIS_BUILD, no_lookup)) == "the release address doesn't read");
}

TEST_CASE("the release check asks no proxy, whatever the environment names", "[update]") {
    ReleaseServer server;
    server.answer(release_answer("v0.3.0"));
    // The environment names a proxy on this machine, which would answer with
    // another release, and no host to reach without it.
    ReleaseServer proxy;
    proxy.answer(release_answer("v9.9.9"));
    set_environment("http_proxy", std::format("http://127.0.0.1:{}", proxy.port()));
    set_environment("no_proxy", "");
    set_environment("NO_PROXY", "");

    wh::utils::Background<ReleaseAnswer> check([&] { return check_release(server.url(), THIS_BUILD, {}); });
    const bool done = wh::test::until([&] {
        server.update();
        proxy.update();
        return check.done();
    });
    set_environment("http_proxy", "");

    REQUIRE(done);
    CHECK(check.take() == newer("0.3.0"));
    CHECK(server.requests().size() == 1);
    CHECK(proxy.requests().empty());
}

TEST_CASE("the release check says why it couldn't tell", "[update]") {
    ReleaseServer server;

    SECTION("GitHub has no such release") {
        server.answer(http_answer("404 Not Found", R"({"message":"Not Found"})"));
        CHECK(error_of(asked(server, server.url())) == "GitHub answered 404");
    }

    SECTION("the latest tag isn't a release version") {
        server.answer(release_answer("nightly"));
        CHECK(error_of(asked(server, server.url())) == "GitHub's answer names no release version");
    }

    SECTION("this build's own version doesn't read") {
        server.answer(release_answer("v0.3.0"));
        CHECK(error_of(asked(server, server.url(), {}, "banana")) == "this build's version banana doesn't read");
    }

    SECTION("the answer is far larger than a release") {
        server.answer(http_answer("200 OK", std::string(std::size_t{300} * 1024, 'x')));
        CHECK(error_of(asked(server, server.url())) == "GitHub's answer is too large");
    }

    SECTION("an answer that doesn't say how long it is grows far larger than a release") {
        server.answer("HTTP/1.1 200 OK\r\nConnection: close\r\n\r\n" + std::string(std::size_t{300} * 1024, 'x'));
        CHECK(error_of(asked(server, server.url())) == "GitHub's answer is too large");
    }

    SECTION("an answer as large as the most that is read is read whole") {
        constexpr std::size_t MOST = std::size_t{256} * 1024;
        std::string body = R"({"tag_name":"v0.3.0","body":")";
        body.append(MOST - body.size() - 2, 'x');
        body += R"("})";
        REQUIRE(body.size() == MOST);
        server.answer(http_answer("200 OK", body));
        CHECK(asked(server, server.url()) == newer("0.3.0"));
    }

    SECTION("the server hangs up without an answer") {
        // The number is curl's own, as its documents list it: 52 for a server
        // that sent nothing, 56 where the system says the connection was
        // reset instead.
        server.answer("");
        const std::string error = error_of(asked(server, server.url()));
        CAPTURE(error);
        CHECK((error.starts_with("curl error 52: ") || error.starts_with("curl error 56: ")));
    }
}

TEST_CASE("the release check looks a host name up and asks at its addresses", "[update]") {
    ReleaseServer server;
    server.answer(release_answer("v0.3.0"));

    SECTION("through the system, as the app does") { CHECK(asked(server, server.url("localhost")) == newer("0.3.0")); }

    SECTION("once the lookup has its answer") {
        std::string asked_name;
        int asks_left = 3;
        const ReleaseCheckOptions slow{.start_lookup = [&](std::string_view host) -> HostLookup {
            asked_name = host;
            return [&asks_left]() -> std::optional<Addresses> {
                if (asks_left > 0) {
                    --asks_left;
                    return std::nullopt;
                }
                return Addresses{wh::network::LOOPBACK};
            };
        }};
        CHECK(asked(server, server.url("localhost"), slow) == newer("0.3.0"));
        CHECK(asked_name == "localhost");
        CHECK(asks_left == 0);
    }

    SECTION("at the next address when the first has no server") {
        // Nothing listens at 127.0.0.2: the server is on 127.0.0.1 alone.
        const ReleaseCheckOptions two = looked_up_as({wh::network::LOOPBACK + 1U, wh::network::LOOPBACK});
        CHECK(asked(server, server.url("localhost"), two) == newer("0.3.0"));
    }
}

TEST_CASE("the release check gives up on a host it can't find", "[update]") {
    ReleaseServer server;

    SECTION("a name nobody knows") {
        CHECK(error_of(asked(server, server.url("localhost"), looked_up_as({}))) == "the release host doesn't resolve");
    }

    SECTION("a lookup that takes longer than the check may") {
        const ReleaseCheckOptions short_limit{.time_limit_ms = 50, .start_lookup = never_done};
        CHECK(error_of(asked(server, server.url("localhost"), short_limit)) == "the update check timed out");
    }

    SECTION("a lookup still running when the check is stopped") {
        const ReleaseCheckOptions stopped{.cancelled = std::make_shared<std::atomic<bool>>(false),
                                          .start_lookup = never_done};
        const std::string url = server.url("localhost");
        wh::utils::Background<ReleaseAnswer> check([&] { return check_release(url, THIS_BUILD, stopped); });
        stopped.cancelled->store(true);
        REQUIRE(wh::test::until([&] { return check.done(); }));
        CHECK(error_of(check.take()) == "the update check was cancelled");
    }

    SECTION("a lookup that throws") {
        const ReleaseCheckOptions throwing{
            .start_lookup = [](std::string_view) -> HostLookup { throw std::runtime_error("no resolver"); }};
        CHECK(error_of(asked(server, server.url("localhost"), throwing)) == "the update check failed: no resolver");
    }

    // The server was never asked.
    CHECK(server.requests().empty());
    CHECK(server.waiting() == 0);
}

TEST_CASE("the release check keeps to its time limit", "[update]") {
    ReleaseServer server;

    SECTION("no time at all asks nobody") {
        CHECK(error_of(asked(server, server.url(), {.time_limit_ms = 0})) == "the update check timed out");
        CHECK(server.requests().empty());
    }

    SECTION("a server that never answers") {
        // No answer is queued, so the request is kept waiting.
        CHECK(error_of(asked(server, server.url(), {.time_limit_ms = 300})) == "the update check timed out");
    }

    SECTION("less than a second is enough for an answer that comes at once") {
        // curl timing a lookup by signal would refuse any wait under a
        // second, even with the address already in its hands.
        server.answer(release_answer("v0.3.0"));
        CHECK(asked(server, server.url(), {.time_limit_ms = 900}) == newer("0.3.0"));
    }
}
