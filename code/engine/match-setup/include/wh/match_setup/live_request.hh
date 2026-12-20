// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::live_request -- the match request of an offline match, as
// WA.exe's offline screen leaves it for the match's start: the teams the
// player added from the team store with the lobby's alliance, worm count and
// handicap, no player slots (every team plays for this machine, player 0), the
// active scheme, the map the screen built or an image landscape of the map
// library, and logic version 500. The match then sets up as a replay of it
// would (set_up_match), with the recording flag off.
//
// WA.exe writes this request into the replay's header, so request_from_header
// of an offline replay's header is this request but for what only a played
// recording has: the flag, the formats, the build stamp and the time records.
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/team.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/filesystem/game_folder.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::match_setup {

// The logic version the offline screen sets before its match.
inline constexpr std::int32_t LIVE_LOGIC_VERSION = 500;
// The worm count the lobby gives a team it adds.
inline constexpr std::int8_t LOBBY_WORM_COUNT = 3;
// The six team selectors.
inline constexpr std::size_t LIVE_TEAM_SLOTS = 6;

// A team of the team store, as the lobby holds it.
struct LiveTeam {
    assets::Team team;
    // Its place in the store.
    std::int8_t store_index = 0;
    // 0..5; the lobby gives an added team the first free one.
    std::int8_t alliance = 0;
    std::int8_t worm_count = LOBBY_WORM_COUNT;  // 1..8
    std::int8_t handicap = 0;
};

struct LiveChoices {
    // The active scheme and its built-in index, -1 for a scheme file.
    std::array<std::uint8_t, 402> scheme{};
    std::int8_t builtin_scheme = -1;
    std::vector<LiveTeam> teams;  // in the order the lobby added them
    // The map the screen built: data\current.thm, which the replay's map
    // block carries.
    std::vector<std::uint8_t> map_thm;
    // An image landscape of the map library in its place, by name (descriptor
    // kind -2). Its seed is the rolling seed, which the screen's pick set
    // (named_map_seed).
    std::optional<std::string> named_map;
    // The setup's seed as the match starts.
    std::uint32_t rolling_seed = 0;
    // The blood level default, which WA.exe starts with at 1.
    std::uint8_t blood_default = 1;
    // The registry's option divided by 20, 0 by default.
    std::uint8_t rope_knock_default = 0;
    sim::setup::HostSwitches host;
    // WORMHEAD's own: the match's WORMHEAD rules (wh/assets/game_files/
    // wormhead_rules.hh), empty for a match WA.exe plays. WA's setup takes no
    // part in them: the match plays them once it has run.
    std::vector<std::uint8_t> wormhead_rules{};
};

struct LiveRequest {
    sim::setup::MatchRequest request;
    assets::LandSource land;  // what set_up_match builds the land from
};

// Stops on no team or more than six, a computer team (SetupBlocker::
// COMPUTER_TEAM) and a map WA.exe's theme loader refuses. A built-in scheme
// is read from `builtins`, the player's game's.
[[nodiscard]] std::expected<LiveRequest, sim::setup::SetupStop> live_request(const LiveChoices& choices,
                                                                             const assets::BuiltinSchemes& builtins);

// The seed the screen picks for an image landscape from the machine's random
// bytes `random` (else the time): DATA\ImgHoles\<name>.bin's table chooses it
// (wh::assets::pick_image_map_seed); without the table `random` is the seed.
// The screen picks one as it opens on the map and after each round that the
// match goes on from; it is the next launch's rolling seed and map seed.
[[nodiscard]] std::uint32_t named_map_seed(const filesystem::GameFolder& folder, std::string_view name,
                                           std::uint32_t random);

// The map block WA.exe writes for a map whose descriptor kind is not 0: the
// kind and the seed, then for kinds -3 and -4 the number, for -2 the name up
// to its terminator, without it. (For kind 0 it copies data\current.thm.)
[[nodiscard]] std::vector<std::uint8_t> recorded_map_block(const sim::setup::MatchRequest::MapRequest& map);

// TeamChoice of one lobby team, as the match setup reads it, for player 0.
[[nodiscard]] sim::setup::TeamChoice live_team(const LiveTeam& team);

}  // namespace wh::match_setup
