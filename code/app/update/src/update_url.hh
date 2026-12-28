// SPDX-License-Identifier: GPL-3.0-or-later
// The release check's URLs, parsed and resolved by curl's URL API: how an
// address reads, whether it is a loopback HTTP address for the tests, and
// where a redirect's Location goes.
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
    // The path, starting with '/', and any query.
    std::string path{};
    // The normalized absolute URL curl would ask for.
    std::string url{};

    bool operator==(const UpdateUrl&) const = default;
};

// `text` as an HTTP or HTTPS address with a host, an optional port, no
// user information and no fragment; none otherwise.
[[nodiscard]] std::optional<UpdateUrl> parse_update_url(std::string_view text);

// Whether `url` is plain HTTP on this machine, the tests' way to a loopback
// server.
[[nodiscard]] bool loopback_http_url(const UpdateUrl& url);

// The absolute address `location` names from `base`, following HTTP's rules
// for a relative Location, when it reads as an allowed URL; none otherwise.
[[nodiscard]] std::optional<std::string> resolve_update_location(const UpdateUrl& base, std::string_view location);

}  // namespace wh::update
