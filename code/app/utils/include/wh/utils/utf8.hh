// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <filesystem>
#include <string>
#include <string_view>

namespace wh::utils {

// Text from SDL, TOML or Steam's files is UTF-8. As char8_t a path keeps the
// letters the local code page lacks, which char text would lose on Windows.
[[nodiscard]] std::filesystem::path utf8_path(std::string_view text);

// The path as UTF-8, for the log and the settings file.
[[nodiscard]] std::string utf8_text(const std::filesystem::path& path);

}  // namespace wh::utils
