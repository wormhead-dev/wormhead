// SPDX-License-Identifier: GPL-3.0-or-later
// One read of GitHub's latest release, from the address to the answer. It
// waits for the network, so it runs on UpdateCheck's thread.
#pragma once

#include <wh/update/update_check.hh>

#include <atomic>
#include <memory>
#include <string_view>

namespace wh::update {

// One GitHub latest-release answer, read over HTTPS with curl, for a build
// on `current`: `latest` names the newer release, when there is one. Only
// loopback HTTP addresses are read in plain HTTP, for the tests. Host names
// are resolved through wh-app-network's lookup, and curl connects to the
// resolved addresses. The answer is capped, redirects are followed only
// within the same rule, and the whole exchange has a short time limit. An
// expected failure reads "why".
[[nodiscard]] UpdateOutcome check_release(std::string_view url, std::string_view current,
                                          const std::shared_ptr<std::atomic<bool>>& cancelled = {});

}  // namespace wh::update
