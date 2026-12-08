// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace wh::steam {

// Every folder Steam installed app `app_id` in, across the libraries of each
// of `install_folders`, in the order Steam lists them.
[[nodiscard]] std::vector<std::filesystem::path> app_folders(std::span<const std::filesystem::path> install_folders,
                                                             std::uint32_t app_id);

}  // namespace wh::steam
