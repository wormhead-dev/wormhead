// SPDX-License-Identifier: GPL-3.0-or-later
#include <files/write_failure.hh>

#include <format>
#include <string>
#include <string_view>
#include <system_error>

namespace wh::game {

std::string write_failure(std::string_view file, std::string_view done, const std::error_code& error) {
    // Windows says so of a file another program has open, as the game or a
    // virus scan may for a moment.
    if (error == std::errc::permission_denied || error == std::errc::device_or_resource_busy) {
        return std::format("{} is in use or can't be changed: close the game and try again ({})", file,
                           error.message());
    }

    if (error == std::errc::no_space_on_device) {
        return std::format("the disk {} is on is full", file);
    }

    if (error == std::errc::no_such_file_or_directory) {
        return std::format("{} isn't there any more", file);
    }

    return std::format("{} can't be {}: {}", file, done, error.message());
}

}  // namespace wh::game
