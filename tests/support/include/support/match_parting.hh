// SPDX-License-Identifier: GPL-3.0-or-later
// A match WA recorded, played on a game folder a test writes, and the
// warning it gives at its start.
#pragma once

#include <support/captured_logs.hh>

#include <algorithm>
#include <iterator>
#include <string_view>
#include <vector>

namespace wh::testing {

// The written game's data is not WA's, so a match WA recorded sets up
// with another start checksum than its recording's, and says so at once.
inline constexpr std::string_view PARTED_AT_START = "the match parts from its recording at step 1: it sets up with";

// What was warned of besides that.
inline std::vector<Logged> warnings_besides_start(const CapturedLogs& logs) {
    std::vector<Logged> others;
    std::ranges::copy_if(logs.warnings(), std::back_inserter(others),
                         [](const Logged& warning) { return !warning.text.starts_with(PARTED_AT_START); });
    return others;
}

}  // namespace wh::testing
