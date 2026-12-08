// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::build_land and read_land_facts -- the map stage of the
// setup: WA.exe's landscape generator writes data\land.dat from the replay's
// map and the theme's archive, and the landscape and the match read it back.
#pragma once

#include <wh/assets/landgen/land_builder.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sim/setup/land_facts.hh>
#include <wh/sim/setup/land_limits.hh>
#include <wh/sim/setup/settings_finish.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::match_setup {

// land.dat as the match reads it.
struct LandRead {
    sim::setup::LandFacts facts;
    // The theme directory land.dat records ("data\Level\Snow") when the
    // match takes the theme's art (its level-art flag is set, or its art has
    // 0x40 colours or fewer), for load_game_data; empty otherwise.
    std::string level_directory;

    friend bool operator==(const LandRead&, const LandRead&) = default;
};

struct BuiltLand {
    std::vector<std::uint8_t> land_dat;  // what WA.exe writes to data\land.dat
    LandRead read;
    // What the replay reader stores after the land; nothing after a seeded or
    // named map, whose paths jump past the store.
    std::optional<sim::setup::MapChoice> map;

    friend bool operator==(const BuiltLand&, const BuiltLand&) = default;
};

// A map of the map library, as a match builds it: its picture, the file
// assets::named_map_path names in `folder`, and `rolling_seed`, which builds
// its objects. None when the library has no file of the name.
[[nodiscard]] std::optional<assets::NamedMap> read_named_map(const filesystem::GameFolder& folder,
                                                             std::string_view name, std::uint32_t rolling_seed);

// land.dat's facts. Stops on a file that does not read.
[[nodiscard]] std::expected<LandRead, sim::setup::SetupStop> read_land_facts(std::span<const std::uint8_t> land_dat);

// The land for `source` under `limits`, from the theme's Level.dir in
// `folder`; a seeded map's rolling seed and logic version, and a named map's
// picture and rolling seed, must be filled in. Stops on a drawn map whose
// picture does not decode, and on a theme the folder lacks.
[[nodiscard]] std::expected<BuiltLand, sim::setup::SetupStop> build_land(const assets::LandSource& source,
                                                                         const sim::setup::LandLimits& limits,
                                                                         const filesystem::GameFolder& folder);

}  // namespace wh::match_setup
