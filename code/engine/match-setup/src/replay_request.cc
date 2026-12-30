// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/replay_request.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/wormhead_rules.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <ranges>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace wh::match_setup {

namespace {

namespace wagame = protocol::wagame;
namespace setup = sim::setup;

// Header format 3 adds the built-in scheme byte.
constexpr std::uint16_t BUILTIN_BYTE_FORMAT = 3;

setup::TeamChoice::Name name_of(const wagame::Name& name) {
    return std::visit(
        [](const auto& form) -> setup::TeamChoice::Name {
            if constexpr (std::is_same_v<std::decay_t<decltype(form)>, wagame::RawName>) {
                return form;
            } else {
                return form.bytes;
            }
        },
        name);
}

setup::PlayerChoice player_of(const wagame::PlayerSlot& slot) {
    return {
        .name = slot.name.bytes,
        .info = slot.client_info.bytes,
        .league = slot.league.bytes,
        .machine = slot.machine,
        .team_count = slot.team_count,
        .speech_country = slot.speech_country,
        .flames = slot.flames,
    };
}

setup::TeamChoice team_of(const wagame::TeamSlot& slot) {
    setup::TeamChoice team{
        .player = slot.player,
        .alliance = slot.alliance,
        .wins = slot.wins,
        .name = name_of(slot.name),
        .worm_names = {},
        .speech_from_data_root = slot.speech_from_data_root != 0,
        .speech_bank = slot.speech_bank.bytes,
        .fanfare_built_in = slot.fanfare_built_in,
        .fanfare = slot.fanfare.bytes,
        .worm_count = slot.worm_count,
        .handicap = slot.handicap,
        .passive = slot.passive,
        .store_index = slot.store_index,
        .team_weapon = slot.team_weapon,
        .gravestone = slot.gravestone,
        .flag_palette = slot.flag_palette,
        .flag_pixels = slot.flag_pixels,
        .grave_palette = slot.grave_palette,
        .grave_pixels = slot.grave_pixels,
    };
    std::ranges::transform(slot.worm_names, team.worm_names.begin(), name_of);
    return team;
}

setup::AllianceChoice alliances_of(const wagame::AllianceSetup& alliances) {
    setup::AllianceChoice choice{.mode = alliances.earlier_games, .lead = 0, .entries = {}, .worm_select = {}};

    if (!alliances.order) {
        return choice;
    }

    choice.lead = alliances.order->lead;
    choice.worm_select = alliances.order->worm_select.transform(
        [](std::uint8_t select) { return static_cast<sim::WormSelect>(select); });

    for (const wagame::AllianceEntry& entry : alliances.order->alliances) {
        setup::AllianceChoice::Entry& added = choice.entries.emplace_back();
        added.first_team = entry.first_team;

        if (entry.stock && entry.stock->weapons) {
            added.stocked_weapons = entry.stock->weapons;
        }
    }

    return choice;
}

// The replay's prefix as the game writes it: the frame counter, the online
// byte, the format, one time record, the logic version and the kind.
constexpr std::size_t CREATED_PREFIX_SIZE = 15;
constexpr std::uint16_t CREATED_FORMAT = 20;
// Settings byte 8: stockpiling, which gives each alliance its stocked row.
constexpr std::size_t STOCKPILING_OPTION = 8;

wagame::Name header_name(const setup::TeamChoice::Name& name) {
    return std::visit(
        [](const auto& form) -> wagame::Name {
            if constexpr (std::is_same_v<std::decay_t<decltype(form)>, std::vector<std::uint8_t>>) {
                return wagame::CountedString<16>{.bytes = form};
            } else {
                return form;
            }
        },
        name);
}

wagame::PlayerSlot player_slot(const setup::PlayerChoice& player) {
    return {
        .marker = 1,
        .name = {.bytes = player.name},
        .client_info = {.bytes = player.info},
        .league = {.bytes = player.league},
        .machine = player.machine,
        .team_count = player.team_count,
        .speech_country = player.speech_country,
        .flames = player.flames,
    };
}

wagame::TeamSlot team_slot(const setup::TeamChoice& team) {
    wagame::TeamSlot slot{
        .marker = 1,
        .player = team.player,
        .alliance = team.alliance,
        .wins = team.wins,
        .name = header_name(team.name),
        .worm_names = {},
        .speech_from_data_root = static_cast<std::uint8_t>(team.speech_from_data_root ? 1 : 0),
        .speech_bank = {.bytes = team.speech_bank},
        // The game writes it at every header format (20 >= 14).
        .fanfare_built_in = team.fanfare_built_in.value_or(0),
        .fanfare = {.bytes = team.fanfare},
        .worm_count = team.worm_count,
        .handicap = team.handicap,
        .passive = team.passive,
        .store_index = team.store_index,
        .team_weapon = team.team_weapon,
        .gravestone = team.gravestone,
        .flag_palette = team.flag_palette,
        .flag_pixels = team.flag_pixels,
        .grave_palette = team.grave_palette,
        .grave_pixels = team.grave_pixels,
    };
    std::ranges::transform(team.worm_names, slot.worm_names.begin(), header_name);
    return slot;
}

wagame::AllianceSetup alliance_setup(const setup::AllianceChoice& choice, bool stockpiling) {
    wagame::AllianceSetup alliances{.earlier_games = choice.mode, .order = {}};

    if (choice.mode == 0) {
        return alliances;
    }

    wagame::AllianceOrder& order = alliances.order.emplace();
    order.lead = choice.lead;
    order.worm_select = choice.worm_select.transform([](sim::WormSelect select) { return std::to_underlying(select); });

    for (const setup::AllianceChoice::Entry& entry : choice.entries) {
        wagame::AllianceEntry& added = order.alliances.emplace_back();
        added.first_team = entry.first_team;

        if (stockpiling) {
            added.stock = wagame::StockedWeapons{.marker = static_cast<std::uint8_t>(entry.stocked_weapons ? 1 : 0),
                                                 .weapons = entry.stocked_weapons};
        }
    }

    return alliances;
}

// The rules WORMHEAD's part of a file gives the match.
std::expected<sim::WormheadRules, setup::SetupStop> recorded_rules(const wagame::WormheadPart& part) {
    if (part.logic_version > sim::WORMHEAD_LOGIC_VERSION) {
        return std::unexpected(
            setup::SetupStop{.blocker = setup::SetupBlocker::NEWER_RULES,
                             .detail = "a recording at a later logic version of WORMHEAD's than this build's"});
    }

    if (part.logic_version < sim::WORMHEAD_LOGIC_VERSION) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNREADABLE_RULES,
                                                .detail = "a logic version WORMHEAD never had"});
    }

    const auto rules = wormhead_rules_for_match(part.rules);
    if (!rules) {
        return std::unexpected(rules.error());
    }

    if (!*rules) {
        return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNREADABLE_RULES,
                                                .detail = "a WORMHEAD recording whose rules change nothing"});
    }

    return **rules;
}

}  // namespace

wagame::Header header_from_request(const setup::MatchRequest& request, std::uint32_t creation_time,
                                   const wagame::BuildStamp& build_stamp) {
    wagame::Header header;
    header.prefix = {
        .recorded_online = request.peers != 0,
        .peers = request.peers,
        .format_version = CREATED_FORMAT,
        .times = {{.time = creation_time, .kind = wagame::TimestampKind::CREATION}},
        .logic_version = request.logic_version,
        .kind = wagame::BodyKind::MATCH,
        .size = CREATED_PREFIX_SIZE,
    };

    wagame::MatchSetup match;
    assets::SchemeBody body;
    std::ranges::copy(request.scheme, body.bytes.begin());
    // The bytes the version holds: the options and weapons (V1), the super
    // weapons (V2) and the extended options up to the last that is not
    // WA.exe's default (V3).
    const assets::SchemeClassification cut = assets::classify_scheme(body);
    const std::size_t kept = cut.version == assets::SchemeVersion::V1
                                 ? assets::SCHEME_SUPER_WEAPONS_OFFSET
                                 : assets::SCHEME_EXTENDED_OFFSET + cut.extended_length;
    match.scheme.builtin = request.builtin_scheme;
    match.scheme.version = static_cast<wagame::SchemeVersion>(std::to_underlying(cut.version));
    match.scheme.data.assign(body.bytes.begin(), body.bytes.begin() + static_cast<std::ptrdiff_t>(kept));
    match.seed = request.rolling_seed;
    match.blood_level_default = request.blood_default;
    match.rope_pushes_worm_default = request.rope_knock_default;
    match.local_name.bytes = request.local_name;
    match.local_slot = request.local_slot;

    for (std::size_t slot = 0; slot < request.players.size(); ++slot) {
        if (const auto& player = request.players[slot]) {
            match.players[slot] = player_slot(*player);
        }
    }

    match.alliances = alliance_setup(request.alliances, request.scheme[STOCKPILING_OPTION] != 0);
    header.setup = std::move(match);

    header.build_stamp = build_stamp;

    if (request.wormhead_rules) {
        // Rules no block holds leave the part without any, which write_header
        // refuses.
        header.wormhead = wagame::WormheadPart{
            .logic_version = sim::WORMHEAD_LOGIC_VERSION,
            .online = request.host.recorded_over_network.value_or(request.host.network),
            .rules = wormhead_rules_block(*request.wormhead_rules).value_or(std::vector<std::uint8_t>{})};
    }

    for (std::size_t slot = 0; slot < request.teams.size(); ++slot) {
        if (const auto& team = request.teams[slot]) {
            header.teams[slot] = team_slot(*team);
        }
    }

    return header;
}

std::expected<setup::MatchRequest, setup::SetupStop> request_from_header(const wagame::Header& header,
                                                                         const setup::HostSwitches& host,
                                                                         const assets::BuiltinSchemes& builtins) {
    const auto* match = std::get_if<wagame::MatchSetup>(&header.setup);
    if (match == nullptr) {
        return std::unexpected(setup::SetupStop{setup::SetupBlocker::MISSION, "header kinds 2 and 3"});
    }

    const wagame::HeaderSummary& prefix = header.prefix;
    if (prefix.format_version < BUILTIN_BYTE_FORMAT) {
        return std::unexpected(
            setup::SetupStop{setup::SetupBlocker::BUILTIN_BEFORE_FORMAT_3, "a built-in scheme's number"});
    }

    setup::MatchRequest request;
    request.host = host;

    if (header.wormhead) {
        auto rules = recorded_rules(*header.wormhead);
        if (!rules) {
            return std::unexpected(rules.error());
        }

        request.wormhead_rules = *rules;
        request.host.recorded_over_network = header.wormhead->online;
    }

    request.logic_version = prefix.logic_version;
    request.container_format = header.container_format;
    request.header_format = prefix.format_version;
    request.build = header.build_stamp ? static_cast<std::int32_t>(header.build_stamp->build()) : -1;
    request.recorded_online = prefix.recorded_online;
    request.peers = prefix.peers;
    request.plays_recording = true;

    // The game puts each record at the front of the history.
    for (const wagame::TimeRecord& record : std::views::reverse(prefix.times)) {
        request.history.push_back({.time = record.time, .kind = std::to_underlying(record.kind)});
    }

    const wagame::SchemeBlock& scheme = match->scheme;
    const auto body = assets::scheme_from_replay(builtins, scheme.builtin,
                                                 static_cast<assets::SchemeVersion>(scheme.version), scheme.data);
    std::ranges::copy(body.bytes, request.scheme.begin());
    request.builtin_scheme = scheme.builtin.value_or(-1);

    if (request.builtin_scheme >= 0) {
        const auto file = builtins.file(request.builtin_scheme);
        request.builtin_resource.assign(file.begin(), file.end());
    }

    request.blood_default = match->blood_level_default;
    request.rope_knock_default = match->rope_pushes_worm_default;
    request.local_name = match->local_name.bytes;
    // Below header format 9 the value is -1 with players, 0 without; only
    // its low byte is kept.
    const bool has_players = std::ranges::any_of(match->players, [](const auto& slot) { return slot.has_value(); });
    request.local_slot = match->local_slot.value_or(has_players ? 0xFF : 0);

    for (std::size_t slot = 0; slot < match->players.size(); ++slot) {
        if (const auto& player = match->players[slot]) {
            request.players[slot] = player_of(*player);
        }
    }

    for (std::size_t slot = 0; slot < header.teams.size(); ++slot) {
        const auto& team = header.teams[slot];
        if (!team) {
            continue;
        }

        // A negative player is a computer team; its play is out of scope.
        if (team->player < 0) {
            return std::unexpected(setup::SetupStop{setup::SetupBlocker::COMPUTER_TEAM, "a computer team"});
        }

        request.teams[slot] = team_of(*team);
    }

    request.alliances = alliances_of(match->alliances);
    request.rolling_seed = match->seed;
    return request;
}

}  // namespace wh::match_setup
