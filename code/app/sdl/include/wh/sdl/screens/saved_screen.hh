// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>

namespace wh::sdl {

// A screen as the app keeps it from one run to the next: its name, as
// screen_names gives it, and the id the system gives its monitor, the same
// after a restart or a replug into the same port. The id is Windows' device
// path for the monitor; empty on other systems, and where Windows doesn't
// say.
struct SavedScreen {
    std::string name{};
    std::string id{};

    bool operator==(const SavedScreen&) const = default;
};

}  // namespace wh::sdl
