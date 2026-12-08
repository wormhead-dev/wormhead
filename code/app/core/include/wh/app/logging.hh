// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <expected>
#include <filesystem>
#include <string>

namespace wh::app {

// spdlog's default logger writes to the console and to wormhead.log in
// `folder`, the two runs before kept as wormhead.1.log and wormhead.2.log.
// Returns the log file, or why it couldn't be opened; the console then logs
// alone. So it does when a log of the runs before can't move up a place, as
// on Windows while another run still writes wormhead.log: every log then
// stays where it was.
[[nodiscard]] std::expected<std::filesystem::path, std::string> start_logging(const std::filesystem::path& folder);

}  // namespace wh::app
