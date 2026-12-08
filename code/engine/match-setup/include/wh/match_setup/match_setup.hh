// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::set_up_match -- a match set up from its request and its map
// in /play's order (docs/design/setup.md, 4.9): the pre-match
// (prepare_settings), the land (the landscape generator's gates and land.dat),
// the settings after the land (finish_settings), the game data, the
// construction (init_match_world, finalize_match_data, construct_objects) and
// the start checksum WA.exe sends as command 9.
#pragma once

#include <wh/assets/landgen/land_builder.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/match_setup/game_data_loader.hh>
#include <wh/match_setup/match_land.hh>
#include <wh/sim/setup/built_match.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <cstdint>
#include <expected>
#include <memory>
#include <vector>

namespace wh::match_setup {

// Every stage's result, for a diff against WA.exe's recorded checkpoints.
// The stages are large (a match state is hundreds of kilobytes), so they
// live on the heap.
struct SetupTrace {
    std::unique_ptr<const sim::setup::PreMatch> prepared;  // S0: what the replay reader gives back
    std::unique_ptr<const BuiltLand> land;
    std::unique_ptr<const sim::setup::PreMatch> launched;    // S1's block: after finish_settings
    std::unique_ptr<const sim::setup::BuiltMatch> world;      // S2
    std::unique_ptr<const sim::setup::BuiltMatch> finalized;  // S3
};

struct SetUpMatch {
    std::unique_ptr<sim::setup::BuiltMatch> built;  // S4
    std::uint32_t start_checksum = 0;
    // The land as WA.exe writes it to data\land.dat: what a front end draws
    // the match's land from.
    std::vector<std::uint8_t> land_dat;
};

// The land alone, as set_up_match builds it, for a picture of the map.
// Stops where the pre-match or the land stops.
[[nodiscard]] std::expected<BuiltLand, sim::setup::SetupStop> set_up_land(const sim::setup::MatchRequest& request,
                                                                          const assets::LandSource& source,
                                                                          const filesystem::GameFolder& folder);

// Stops where any stage stops; a game data error as UNPORTED with the
// archive or record that failed.
[[nodiscard]] std::expected<SetUpMatch, sim::setup::SetupStop> set_up_match(const sim::setup::MatchRequest& request,
                                                                            const assets::LandSource& source,
                                                                            const filesystem::GameFolder& folder,
                                                                            GfxArchive archive,
                                                                            SetupTrace* trace = nullptr);

}  // namespace wh::match_setup
