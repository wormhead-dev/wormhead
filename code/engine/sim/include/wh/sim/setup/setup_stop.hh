// SPDX-License-Identifier: GPL-3.0-or-later
// Where and why wh-sim stopped setting a match up.
#pragma once

#include <wh/sim/setup/setup_blocker.hh>

#include <string_view>

namespace wh::sim::setup {

struct SetupStop {
    SetupBlocker blocker = SetupBlocker::UNPORTED;
    std::string_view detail;  // a literal, as Unported's notes are

    friend bool operator==(const SetupStop&, const SetupStop&) = default;
};

}  // namespace wh::sim::setup
