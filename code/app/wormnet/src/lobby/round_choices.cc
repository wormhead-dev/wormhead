// SPDX-License-Identifier: GPL-3.0-or-later
#include <lobby/round_choices.hh>

#include <wh/protocol/lobby/messages.hh>

#include <algorithm>
#include <bit>
#include <cstdint>
#include <string>

namespace wh::wormnet {

// The lobby's tables are copied whole, row by row and slot by slot.
static_assert(protocol::lobby::PLAYER_ROWS == match_setup::ONLINE_PLAYER_ROWS);
static_assert(protocol::lobby::TEAM_SLOTS == match_setup::ONLINE_TEAM_SLOTS);

match_setup::OnlineChoices joined_choices(const protocol::lobby::Client& client, std::string_view nick,
                                          bool from_wormnet) {
    match_setup::OnlineChoices choices;
    std::ranges::copy(client.rows(), choices.players.begin());
    for (const protocol::lobby::LobbyTeam& team : client.teams()) {
        choices.teams.at(team.slot) = team.data;
    }

    choices.local_slot = static_cast<std::uint8_t>(client.own_row());
    choices.local_name = std::string(nick);
    choices.scheme = client.scheme();
    choices.builtin_scheme = static_cast<std::int8_t>(client.scheme_builtin());
    choices.map_name = client.map().name;
    choices.map_flag = client.map().flag;
    choices.map_thm = client.map().file;
    choices.wormhead_rules = client.wormhead_rules();
    if (const auto& start = client.start()) {
        choices.seed = std::bit_cast<std::uint32_t>(start->seed);
        // The client already gave a start without one the lobby's version.
        choices.logic_version = start->logic_version.value_or(client.version());
    }

    choices.from_wormnet = from_wormnet;
    // The blood and rope-knock defaults stay OnlineChoices' own, not the
    // player's settings: the lobby doesn't carry them, and every machine
    // must set the round up alike.
    return choices;
}

match_setup::OnlineChoices hosted_choices(const protocol::lobby::Host& host, std::string_view nick, std::uint32_t seed,
                                          bool from_wormnet) {
    match_setup::OnlineChoices choices;
    std::ranges::copy(host.rows(), choices.players.begin());
    for (const protocol::lobby::LobbyTeam& team : host.teams()) {
        choices.teams.at(team.slot) = team.data;
    }

    choices.local_slot = 0;
    choices.local_name = std::string(nick);
    choices.scheme = host.scheme().body;
    choices.builtin_scheme = static_cast<std::int8_t>(host.scheme().builtin);
    const protocol::lobby::HostedMap& map = host.map();
    if (map.named) {
        choices.map_name = protocol::lobby::map_text(*map.named);
        // The descriptor's last byte, +35 of opcode 32: the flag a player's
        // lobby reads as its map's.
        choices.map_flag = map.named->back() != 0;
    } else {
        choices.map_thm = map.file;
    }

    choices.seed = seed;
    choices.logic_version = host.logic_version();
    choices.from_wormnet = from_wormnet;
    choices.wormhead_rules = host.wormhead_rules();
    return choices;
}

}  // namespace wh::wormnet
