// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <string>

namespace wh::sdl {

// The user's folder for the app's own files (%APPDATA%\<organisation>\<name>
// on Windows), made if it is missing.
[[nodiscard]] std::expected<std::filesystem::path, std::string> user_folder(const char* organisation, const char* name);
// The folder the running executable is in, where the app's own files are.
[[nodiscard]] std::expected<std::filesystem::path, std::string> base_folder();
// The user's home folder.
[[nodiscard]] std::expected<std::filesystem::path, std::string> home_folder();

// When the file at `path` was last written, as a Windows FILETIME counts:
// 100-nanosecond steps since 1 January 1601 (SDL_GetPathInfo). None when
// it can't be read.
[[nodiscard]] std::optional<std::uint64_t> file_write_time(const std::filesystem::path& path);

}  // namespace wh::sdl
