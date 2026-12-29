// SPDX-License-Identifier: GPL-3.0-or-later
// The release check's addresses, read by curl's URL parser: how an address
// reads, whether it is plain HTTP on this machine, which the tests use, and
// where a redirect's Location leads.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wh::update {

struct UpdateUrl {
    std::string scheme{};
    // Lower-cased IPv4 address or host name; no user information.
    std::string host{};
    std::uint16_t port = 0;
    // The normalized absolute URL curl would ask for.
    std::string url{};

    bool operator==(const UpdateUrl&) const = default;
};

// `text` as an HTTP or HTTPS address with a host, an optional port, no
// user information and no fragment; none otherwise.
[[nodiscard]] std::optional<UpdateUrl> parse_update_url(std::string_view text);

// Whether `url` is plain HTTP on this machine (127.0.0.1 or localhost), the
// tests' way to a server of their own.
[[nodiscard]] bool loopback_http_url(const UpdateUrl& url);

// Whether the check asks `url` at all: any HTTPS address, and plain HTTP on
// this machine alone.
[[nodiscard]] bool may_ask(const UpdateUrl& url);

// Whether a redirect from `from`, an address the check asks, is followed to
// `to`: from an HTTPS address to another, and from plain HTTP on this
// machine to plain HTTP on it. An answer never moves the check from HTTPS to
// plain HTTP, nor a test from this machine to the network.
[[nodiscard]] bool may_follow(const UpdateUrl& from, const UpdateUrl& to);

// Where `location`, a redirect's Location, leads from `base`, by HTTP's rules
// for a relative one; none when it doesn't read as parse_update_url reads an
// address.
[[nodiscard]] std::optional<UpdateUrl> resolve_update_location(const UpdateUrl& base, std::string_view location);

}  // namespace wh::update
