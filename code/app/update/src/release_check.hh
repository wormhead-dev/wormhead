// SPDX-License-Identifier: GPL-3.0-or-later
// One read of GitHub's latest release, from the address to the answer. It
// waits for the network, so it runs on UpdateCheck's thread.
#pragma once

#include <wh/update/update_check.hh>

#include <atomic>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

namespace wh::update {

// The longest a check waits for the network, lookups and redirects included.
inline constexpr std::int64_t CHECK_TIME_LIMIT_MS = 6000;

// A host name's lookup, asked again and again: none while it still runs,
// then the name's IPv4 addresses, and no address when the name is unknown.
using HostLookup = std::function<std::optional<std::vector<std::uint32_t>>()>;

// How one check runs. The defaults are the app's.
struct ReleaseCheckOptions {
    // Set from another thread, it ends the check at its next step, a few
    // milliseconds later while the check waits for a lookup or the network.
    std::shared_ptr<std::atomic<bool>> cancelled{};
    std::int64_t time_limit_ms = CHECK_TIME_LIMIT_MS;
    // Starts the lookup of a host name. Empty asks the system through
    // wh-app-network, as the app does; the tests answer themselves.
    std::function<HostLookup(std::string_view host)> start_lookup{};
};

// Asks `url`, GitHub's latest-release address, which release is the latest,
// for a build on `current`. It never throws: what went wrong is the answer's
// error, in words for the log.
//
// - Only HTTPS is asked. Plain HTTP is asked on this machine alone
//   (127.0.0.1 or localhost), which is how the tests answer.
// - The host's name is looked up here and the request connects to the
//   addresses found, so no wait for the network is longer than the time
//   limit. The lookup is IPv4 only: on a network with IPv6 alone the check
//   finds no host.
// - No proxy is asked, whatever the environment names.
// - On Windows the system checks the server's certificate, in one call that
//   neither the stop nor the time limit cuts short. It can take seconds when
//   the system asks whether the certificate was revoked. A certificate
//   nobody can be asked about is taken as not revoked.
// - A redirect is followed to another HTTPS address (from this machine, to
//   another HTTP address on it), three at most.
// - No more than 256 KB of an answer is read.
[[nodiscard]] ReleaseAnswer check_release(std::string_view url, std::string_view current,
                                          const ReleaseCheckOptions& options = {});

}  // namespace wh::update
