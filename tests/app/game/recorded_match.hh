// SPDX-License-Identifier: GPL-3.0-or-later
// An offline match WA recorded, set up from the installed game (WA_GAME_DIR)
// as the app's match sets it up, for the tests of what the match is drawn
// with.
#pragma once

#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/match_setup/match_setup.hh>
#include <wh/match_setup/replay_map.hh>
#include <wh/match_setup/replay_request.hh>
#include <wh/protocol/wagame.hh>
#include <wh/protocol/wagame_header.hh>
#include <wh/sim/setup/built_match.hh>

#include <support/installed_schemes.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string_view>
#include <utility>
#include <vector>

#ifndef WA_GAME_DIR
#error "WA_GAME_DIR must name the installed game"
#endif

namespace wh::game::testing {

inline constexpr std::string_view GFX_ARCHIVE = "DATA\\Gfx\\Gfx.dir";
// The recording the match tests play.
inline constexpr std::string_view RECORDING = "User\\Games\\2026-07-03 22.34.53 [Offline] 2-UP, 3-UP.WAgame";

struct RecordedMatch {
    std::vector<std::uint8_t> land_dat;
    std::unique_ptr<sim::setup::BuiltMatch> built;
};

// None without the installed game.
inline std::optional<RecordedMatch> recorded_match() {
    namespace wagame = protocol::wagame;

    const filesystem::GameFolder folder(WA_GAME_DIR);
    const auto bytes = folder.read(RECORDING);
    if (!folder.read(GFX_ARCHIVE) || !bytes) {
        return std::nullopt;
    }

    const auto file = wagame::parse(*bytes).value();
    const auto header = wagame::parse_header(file.header, file.container_format).value();
    auto request = match_setup::request_from_header(header, {}, wh::testing::installed_builtin_schemes()).value();
    request.map = match_setup::map_request(file.map_descriptor).value();
    const auto source = match_setup::land_source(file.map_descriptor).value();

    auto set_up = match_setup::set_up_match(request, source, folder, match_setup::GfxArchive::GFX);
    REQUIRE(set_up);
    return RecordedMatch{.land_dat = std::move(set_up->land_dat), .built = std::move(set_up->built)};
}

}  // namespace wh::game::testing
