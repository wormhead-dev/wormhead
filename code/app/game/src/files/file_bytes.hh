// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <vector>

namespace wh::game {

// The whole of `file`, read in one pass; none when it doesn't open, the read
// fails, or it is too big to be a recording (more than 128 MiB).
[[nodiscard]] std::optional<std::vector<std::uint8_t>> file_bytes(const std::filesystem::path& file);

}  // namespace wh::game
