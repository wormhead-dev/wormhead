// SPDX-License-Identifier: GPL-3.0-or-later
// The datasets the tests read that the repository does not hold
// (cmake/Settings.cmake): the matches recorded inside WA.exe
// (WH_RECORDINGS_DIR) and the players' replays (WH_REPLAYS_DIR). A test asks
// for its dataset here and gets the folder; without it the test is skipped,
// or fails where the build asks for every dataset (WH_DATASETS_REQUIRED).
#pragma once

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace wh::testing {

namespace detail {

inline std::filesystem::path dataset(std::string_view folder, std::string_view setting) {
    const std::filesystem::path path(folder);

    if (folder.empty() || !std::filesystem::is_directory(path)) {
        const std::string missing = std::string(setting) + " names no folder (\"" + std::string(folder) + "\")";

        if (WH_DATASETS_REQUIRED) {
            FAIL(missing);
        }

        SKIP(missing);
    }

    return path;
}

}  // namespace detail

// The matches recorded inside WA.exe (.wasim): the parity matches at the top,
// the replays recorded at frame 0 in setup/, a played league game in played/
// and an old format's file in formats/.
inline std::filesystem::path recordings() { return detail::dataset(WH_RECORDINGS_DIR, "WH_RECORDINGS_DIR"); }

// The players' replays (.WAgame) and their manifest.jsonl.
inline std::filesystem::path replays() { return detail::dataset(WH_REPLAYS_DIR, "WH_REPLAYS_DIR"); }

// The recorded matches' folder for a test that plays its own matches too:
// none where it is not set, unless the build asks for every dataset.
inline std::optional<std::filesystem::path> recordings_if_set() {
    std::filesystem::path path(WH_RECORDINGS_DIR);
    if (std::filesystem::is_directory(path)) {
        return path;
    }

    if (WH_DATASETS_REQUIRED) {
        FAIL("WH_RECORDINGS_DIR names no folder (\"" WH_RECORDINGS_DIR "\")");
    }

    return std::nullopt;
}

}  // namespace wh::testing
