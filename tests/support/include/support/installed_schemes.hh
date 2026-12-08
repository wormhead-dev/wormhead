// SPDX-License-Identifier: GPL-3.0-or-later
// The built-in schemes of the installed game (WA_GAME_DIR), for the tests that
// play the game's own recordings and replays: those need the game's real
// built-ins. Without them the test is skipped, or fails where the build asks
// for every dataset (WH_DATASETS_REQUIRED). And the built-ins of any game
// folder a test made, read as the app reads them.
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <filesystem>
#include <utility>

namespace wh::testing {

inline const assets::BuiltinSchemes& installed_builtin_schemes() {
    static const auto SCHEMES = match_setup::game_builtin_schemes(filesystem::GameFolder(WA_GAME_DIR));
    if (SCHEMES.has_value()) {
        return *SCHEMES;
    }

    if (WH_DATASETS_REQUIRED) {
        FAIL("no readable WA.exe in WA_GAME_DIR (\"" WA_GAME_DIR "\")");
    }

    SKIP("no readable WA.exe in WA_GAME_DIR (\"" WA_GAME_DIR "\")");
    std::unreachable();
}

// The built-ins of the WA.exe in `folder`, which a test wrote there
// (SyntheticGame, builtin_schemes_folder): the test fails without them.
inline assets::BuiltinSchemes folder_builtin_schemes(const std::filesystem::path& folder) {
    auto schemes = match_setup::game_builtin_schemes(filesystem::GameFolder(folder));
    if (!schemes) {
        FAIL("the game folder's WA.exe has no built-in schemes that read");
    }

    return std::move(schemes).value();
}

}  // namespace wh::testing
