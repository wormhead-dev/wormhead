// SPDX-License-Identifier: GPL-3.0-or-later
// wh::app::PasswordWindow -- the lobby's password window, as a game joined
// has it, for the menu to follow.
#pragma once

#include <cstdint>
#include <optional>

namespace wh::app {

// Whether the window shows, and the milliseconds left to give the password,
// while they count down.
struct PasswordWindow {
    bool shown = false;
    std::optional<std::int64_t> left_ms;

    friend bool operator==(const PasswordWindow&, const PasswordWindow&) = default;
};

}  // namespace wh::app
