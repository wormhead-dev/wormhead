// SPDX-License-Identifier: GPL-3.0-or-later
// The release check's URLs: how an address reads, whether it is a loopback
// HTTP address for the tests, and where a redirect's Location goes.
#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wh::app {

struct UpdateUrl {
    std::string scheme{};
    // The host as written, with its port when one was given.
    std::string authority{};
    // Lower-cased IPv4 address or host name; no user information.
    std::string host{};
    std::uint16_t port = 0;
    // The path and any query; always starts with '/'.
    std::string path{};

    bool operator==(const UpdateUrl&) const = default;
};

// `text` as an HTTP or HTTPS address, with no user information, a valid
// host and port, and no fragment or control bytes; none otherwise.
[[nodiscard]] std::optional<UpdateUrl> parse_update_url(std::string_view text);

// Whether `url` is plain HTTP on this machine, the tests' way to a loopback
// server.
[[nodiscard]] bool loopback_http_url(const UpdateUrl& url);

// The absolute address `location` names from `base`, following HTTP's rules
// for a relative Location, when it reads as an allowed URL; none otherwise.
[[nodiscard]] std::optional<std::string> resolve_update_location(const UpdateUrl& base, std::string_view location);

}  // namespace wh::app
