// SPDX-License-Identifier: GPL-3.0-or-later
// The recorded matches' files (WH_RECORDINGS_DIR): the parity matches at its
// top and the replays recorded at frame 0 in setup/.
#pragma once

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <span>
#include <string_view>
#include <vector>

namespace wh::sim::testing {

inline std::vector<std::uint8_t> file_bytes(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    std::vector<std::uint8_t> bytes;
    std::transform(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>(), std::back_inserter(bytes),
                   [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

// The .wasim files in `directory`, sorted by name.
inline std::vector<std::filesystem::path> recordings_in(const std::filesystem::path& directory) {
    std::vector<std::filesystem::path> files;

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (entry.path().extension() == ".wasim") {
            files.push_back(entry.path());
        }
    }

    std::ranges::sort(files);
    return files;
}

// A recording that is still a Git LFS pointer file: a folder checked out
// without its large files has these in place of the recordings.
inline bool pointer_file(std::span<const std::uint8_t> bytes) {
    constexpr std::string_view POINTER = "version https://git-lfs";
    return bytes.size() >= POINTER.size() && std::ranges::equal(bytes.first(POINTER.size()), POINTER);
}

}  // namespace wh::sim::testing
