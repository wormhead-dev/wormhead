// SPDX-License-Identifier: GPL-3.0-or-later
// Private helper for reading a bounded number of bytes from an input stream.
#pragma once

#include <wh/filesystem/game_folder.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <istream>
#include <vector>

namespace wh::filesystem {

[[nodiscard]] std::expected<std::vector<std::uint8_t>, ReadError> read_bounded_stream(std::istream& in,
                                                                                      std::size_t most_bytes);

}  // namespace wh::filesystem
