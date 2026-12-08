// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>

namespace wh::app {

// Where the General section's Reset all settings button is: as it was, asking
// to be pressed again, or pressed again, the settings reset.
enum class ResetStep : std::uint8_t {
    NONE,
    ASKED,
    DONE,
};

}  // namespace wh::app
