// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_setup::online_request -- the match request of an online round this
// machine joined, as the game's lobby leaves it when the host
// starts: the start message's seed and logic version, then the lobby's start:
// the host's map, the match's start ("Online") over the lobby's player table
// and team selectors as the host sent them, the active scheme, this machine's
// row and name. The match then sets up as a replay of it would (set_up_match),
// with the recording flag off and over the network (HostSwitches::network),
// unless a host plays alone by the original game's rules: that round has no
// network, as in the original game.
//
// WA.exe writes this request into the round's recording, so
// request_from_header of that recording's header is this request but for what
// only a played recording has (the flag, the formats, the build stamp and the
// time records). The start clears the network peer count before the recording
// is written, so the recording, like the request, has none. The request also
// says whether the round has a network, which WA.exe's recordings leave to
// their number of players (wh::sim::over_network).
#pragma once

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/landgen/land_builder.hh>
#include <wh/match_setup/live_request.hh>
#include <wh/sim/match/round_results.hh>
#include <wh/sim/setup/host_switches.hh>
#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <string>
#include <vector>

namespace wh::match_setup {

// A row of the lobby's player table and a team selector, as the lobby holds
// them.
inline constexpr std::size_t ONLINE_PLAYER_SIZE = 0x78;
inline constexpr std::size_t ONLINE_PLAYER_ROWS = 13;
inline constexpr std::size_t ONLINE_TEAM_SIZE = 0xD7B;
inline constexpr std::size_t ONLINE_TEAM_SLOTS = 6;
using OnlinePlayer = std::array<std::uint8_t, ONLINE_PLAYER_SIZE>;
using OnlineTeam = std::array<std::uint8_t, ONLINE_TEAM_SIZE>;

// What the round starts from.
struct OnlineChoices {
    // A row takes part when its marker is not 0, and so does a selector.
    std::array<OnlinePlayer, ONLINE_PLAYER_ROWS> players{};
    std::array<OnlineTeam, ONLINE_TEAM_SLOTS> teams{};
    std::uint8_t local_slot = 0;  // this machine's row
    std::string local_name;       // the nick this machine joined with
    // The active scheme and its built-in index, -1 for a scheme of the host's
    // own.
    std::array<std::uint8_t, 402> scheme{};
    std::int8_t builtin_scheme = -1;
    // The host's map: a map of the map library by name (lobby opcode 32) with
    // the byte the host sends after it, else the map file it sent
    // (data\current.thm).
    std::string map_name;
    bool map_flag = false;
    std::vector<std::uint8_t> map_thm;
    // The start message's (lobby opcode 28). A named map's land is built
    // from it, and the round starts with it rolled once (roll_seed), as
    // the land's loading leaves it.
    std::uint32_t seed = 0;
    std::int32_t logic_version = 0;
    // The game was joined from WormNET's list, not from the local network's.
    bool from_wormnet = false;
    // The blood and rope defaults, as for an offline match.
    std::uint8_t blood_default = 1;
    std::uint8_t rope_knock_default = 0;
    // The game's WORMHEAD rules block, from the host's greeting, empty for
    // WA's rules.
    std::vector<std::uint8_t> wormhead_rules;
    sim::setup::HostSwitches host;
};

// What WA.exe sets after the match's start, which the request does not carry:
// the Escape menu offers neither a draw nor sudden
// death, and it shows the wins.
struct OnlineMenu {
    bool without_draw = true;
    bool without_sudden_death = true;
    bool without_wins = false;

    friend bool operator==(const OnlineMenu&, const OnlineMenu&) = default;
};

struct OnlineRequest {
    LiveRequest live;
    OnlineMenu menu;
};

// Stops on no team, a computer team (SetupBlocker::COMPUTER_TEAM), a named map
// whose byte from the host is not what a replay of it would derive from its
// name (named_map_cavern), a map file WA.exe's theme loader refuses and
// WORMHEAD rules that do not read (UNREADABLE_RULES), are of a later version
// (NEWER_RULES) or cannot be played (UNPLAYABLE_RULES).
[[nodiscard]] std::expected<OnlineRequest, sim::setup::SetupStop> online_request(
    const OnlineChoices& choices, const assets::BuiltinSchemes& builtins);

// A later round of the online match, which the lobby started from `choices`
// after the round `counted` (count_round's request), `launched` and `results`
// describe: the next round's request over the lobby's players and teams
// (next_round_request), on the lobby's map, from the start's seed as the
// round's setup leaves it (a library map's rolled once, as in the first round)
// and at the start's logic version. Stops as online_request does.
[[nodiscard]] std::expected<OnlineRequest, sim::setup::SetupStop> next_online_request(
    const OnlineChoices& choices, const assets::BuiltinSchemes& builtins, const sim::setup::MatchRequest& counted,
    const sim::setup::PreMatch& launched, const sim::RoundResults& results);

}  // namespace wh::match_setup
