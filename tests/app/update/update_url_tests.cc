// SPDX-License-Identifier: GPL-3.0-or-later
#include <update_url.hh>

#include <wh/update/release_addresses.hh>

#include <catch2/catch_test_macros.hpp>

#include <optional>
#include <string>
#include <string_view>

using wh::update::loopback_http_url;
using wh::update::may_ask;
using wh::update::may_follow;
using wh::update::parse_update_url;
using wh::update::resolve_update_location;
using wh::update::UpdateUrl;

namespace {

UpdateUrl parsed(std::string_view text) {
    const std::optional<UpdateUrl> url = parse_update_url(text);
    REQUIRE(url.has_value());
    return url.value();
}

// Where `location` leads from `base`, as an address; empty when nowhere.
std::string led(std::string_view base, std::string_view location) {
    const std::optional<UpdateUrl> target = resolve_update_location(parsed(base), location);
    return target ? target->url : std::string();
}

}  // namespace

TEST_CASE("a release address reads as a scheme, a host and a port", "[update]") {
    CHECK(parsed("https://api.github.com/repos/wormhead-dev/wormhead/releases/latest") ==
          UpdateUrl{.scheme = "https",
                    .host = "api.github.com",
                    .port = 443,
                    .url = "https://api.github.com/repos/wormhead-dev/wormhead/releases/latest"});
    CHECK(parsed("http://127.0.0.1:8080/releases/latest?x=1") ==
          UpdateUrl{
              .scheme = "http", .host = "127.0.0.1", .port = 8080, .url = "http://127.0.0.1:8080/releases/latest?x=1"});
    CHECK(parsed("http://localhost").port == 80);

    // The scheme and the host read the same in capitals.
    const UpdateUrl capitals = parsed("HTTPS://API.GitHub.com/Releases");
    CHECK(capitals.scheme == "https");
    CHECK(capitals.host == "api.github.com");
}

TEST_CASE("an address the release check has no use for doesn't read", "[update]") {
    CHECK_FALSE(parse_update_url(""));
    CHECK_FALSE(parse_update_url("not a url"));
    CHECK_FALSE(parse_update_url("api.github.com/releases"));
    CHECK_FALSE(parse_update_url("ftp://example.com/releases"));
    // A user's name before the host, which would send it to whoever answers.
    CHECK_FALSE(parse_update_url("https://github.com@example.com/releases"));
    CHECK_FALSE(parse_update_url("https://user:secret@example.com/releases"));
    CHECK_FALSE(parse_update_url("https://example.com/releases#latest"));
    CHECK_FALSE(parse_update_url("https://example.com/releases#"));
    // The lookup is IPv4 only.
    CHECK_FALSE(parse_update_url("https://[::1]/releases"));
    CHECK_FALSE(parse_update_url("https://example.com:0/releases"));
    CHECK_FALSE(parse_update_url("https://example.com:65536/releases"));
    CHECK_FALSE(parse_update_url("https://example.com:port/releases"));
}

TEST_CASE("plain HTTP is asked on this machine alone", "[update]") {
    CHECK(loopback_http_url(parsed("http://127.0.0.1:8080/releases")));
    CHECK(loopback_http_url(parsed("http://localhost/releases")));
    CHECK(loopback_http_url(parsed("http://LOCALHOST/releases")));
    CHECK_FALSE(loopback_http_url(parsed("https://127.0.0.1/releases")));
    CHECK_FALSE(loopback_http_url(parsed("http://127.0.0.2/releases")));
    CHECK_FALSE(loopback_http_url(parsed("http://127.0.0.1.example.com/releases")));
    CHECK_FALSE(loopback_http_url(parsed("http://localhost.example.com/releases")));

    CHECK(may_ask(parsed("https://api.github.com/releases")));
    CHECK(may_ask(parsed("https://127.0.0.1/releases")));
    CHECK(may_ask(parsed("http://127.0.0.1/releases")));
    CHECK_FALSE(may_ask(parsed("http://api.github.com/releases")));
}

TEST_CASE("a redirect is followed from HTTPS to HTTPS, and on this machine to this machine", "[update]") {
    const UpdateUrl github = parsed("https://api.github.com/releases");
    const UpdateUrl here = parsed("http://127.0.0.1:8080/releases");

    CHECK(may_follow(github, parsed("https://api.github.com/other")));
    CHECK(may_follow(github, parsed("https://example.com/releases")));
    CHECK_FALSE(may_follow(github, parsed("http://api.github.com/releases")));
    CHECK_FALSE(may_follow(github, parsed("http://127.0.0.1/releases")));

    CHECK(may_follow(here, parsed("http://127.0.0.1:9090/other")));
    CHECK(may_follow(here, parsed("http://localhost/releases")));
    CHECK_FALSE(may_follow(here, parsed("https://api.github.com/releases")));
    CHECK_FALSE(may_follow(here, parsed("http://example.com/releases")));
}

TEST_CASE("WORMHEAD's own release addresses are HTTPS addresses on GitHub", "[update]") {
    const UpdateUrl latest = parsed(wh::update::LATEST_RELEASE_URL);
    CHECK(may_ask(latest));
    CHECK(latest.scheme == "https");
    CHECK(latest.host == "api.github.com");

    const UpdateUrl page = parsed(wh::update::RELEASES_PAGE_URL);
    CHECK(page.scheme == "https");
    CHECK(page.host == "github.com");
}

TEST_CASE("a redirect's Location leads from the address that sent it", "[update]") {
    constexpr std::string_view BASE = "http://127.0.0.1:8080/releases/latest?page=2";

    CHECK(led(BASE, "https://example.com/a") == "https://example.com/a");
    CHECK(led(BASE, "/other") == "http://127.0.0.1:8080/other");
    CHECK(led(BASE, "next") == "http://127.0.0.1:8080/releases/next");
    CHECK(led(BASE, "?x=1") == "http://127.0.0.1:8080/releases/latest?x=1");
    CHECK(led(BASE, "//localhost:9090/a") == "http://localhost:9090/a");

    CHECK(led(BASE, "").empty());
    CHECK(led(BASE, "ftp://example.com/a").empty());
    CHECK(led(BASE, "http://user@127.0.0.1/a").empty());
    CHECK(led(BASE, "/other#part").empty());
}
