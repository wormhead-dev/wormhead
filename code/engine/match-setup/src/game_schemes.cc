// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/game_schemes.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/filesystem/game_folder.hh>

#include <expected>

namespace wh::match_setup {

std::expected<assets::BuiltinSchemes, assets::BuiltinSchemesFailure> game_builtin_schemes(
    const filesystem::GameFolder& folder) {
    const auto program = folder.read(GAME_PROGRAM_FILE);
    if (!program) {
        return std::unexpected(assets::BuiltinSchemesFailure{.error = assets::BuiltinSchemesError::NO_PROGRAM});
    }
    return assets::BuiltinSchemes::read(*program);
}

}  // namespace wh::match_setup
