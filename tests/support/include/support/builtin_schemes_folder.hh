// SPDX-License-Identifier: GPL-3.0-or-later
// A game folder holding only the made-up WA.exe of builtin_schemes_program.hh,
// for the tests that read the built-in schemes from a folder.
#pragma once

#include <wh/filesystem/game_folder.hh>

#include <support/builtin_schemes_program.hh>
#include <support/temp_folder.hh>

#include <filesystem>

namespace wh::assets::test {

// Written once, and removed as the tests end.
inline const std::filesystem::path& builtin_schemes_folder() {
    static const wh::testing::TempFolder FOLDER("wh-builtin-schemes");
    static const bool WRITTEN = filesystem::GameFolder(FOLDER.root()).write("WA.exe", builtin_schemes_program());
    static_cast<void>(WRITTEN);
    return FOLDER.root();
}

}  // namespace wh::assets::test
