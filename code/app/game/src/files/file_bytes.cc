// SPDX-License-Identifier: GPL-3.0-or-later
#include <files/file_bytes.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <ios>
#include <iterator>
#include <optional>
#include <system_error>
#include <vector>

namespace wh::game {

namespace {

// Far more than the longest match's recording takes: a file bigger is no
// recording, and isn't read whole.
constexpr std::uintmax_t MOST_BYTES = std::uintmax_t{128} * 1024 * 1024;

}  // namespace

std::optional<std::vector<std::uint8_t>> file_bytes(const std::filesystem::path& file) {
    std::error_code error;
    const std::uintmax_t size = std::filesystem::file_size(file, error);
    std::ifstream stream(file, std::ios::binary);
    if (error || size > MOST_BYTES || !stream) {
        return std::nullopt;
    }

    std::vector<std::uint8_t> bytes;
    bytes.reserve(static_cast<std::size_t>(size));
    std::ranges::transform(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>{},
                           std::back_inserter(bytes), [](char unit) { return static_cast<std::uint8_t>(unit); });
    if (stream.bad()) {
        return std::nullopt;
    }

    return bytes;
}

}  // namespace wh::game
