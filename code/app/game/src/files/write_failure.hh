// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <string>
#include <string_view>
#include <system_error>

namespace wh::game {

// Why the game folder's `file` couldn't be `done` ("written", "deleted"), as
// the player can act on it.
[[nodiscard]] std::string write_failure(std::string_view file, std::string_view done, const std::error_code& error);

}  // namespace wh::game
