// SPDX-License-Identifier: GPL-3.0-or-later
// Small changes to a header that parse_header read, for write_header's
// promise: it refuses the changed header, or writes bytes parse_header reads
// back as that header or refuses, never as another header. Used by
// wagame_header_tests and the wagame_header fuzz target.
#pragma once

#include <wh/protocol/wagame_header.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <variant>

namespace wh::protocol::test {

namespace header_mutations {

namespace wagame = wh::protocol::wagame;

template <typename T>
void toggle(std::optional<T>& field, const T& value) {
    if (field) {
        field.reset();
    } else {
        field = value;
    }
}

inline wagame::TeamSlot* first_team(wagame::Header& header) {
    for (auto& team : header.teams) {
        if (team) {
            return &*team;
        }
    }

    return nullptr;
}

// The prefix, the build stamp, a team and the trailing bytes.
inline constexpr std::size_t COMMON_COUNT = 14;
// The setup's own fields.
inline constexpr std::size_t MATCH_COUNT = 11;
inline constexpr std::size_t MISSION_COUNT = 10;

inline void mutate_common(wagame::Header& header, std::size_t which) {
    wagame::TeamSlot* team = first_team(header);

    switch (which) {
    case 0:
        ++header.prefix.format_version;
        break;
    case 1:
        header.prefix.logic_version = header.prefix.logic_version < 10 ? 10 : 9;
        break;
    case 2:
        header.prefix.kind =
            header.prefix.kind == wagame::BodyKind::MATCH ? wagame::BodyKind::MISSION : wagame::BodyKind::MATCH;
        break;
    case 3:
        toggle(header.build_stamp, wagame::BuildStamp{});
        break;
    case 4:
        if (header.build_stamp) {
            header.build_stamp->key = (header.build_stamp->build() == 0x90 ? 0x8Cu : 0x90u) ^ wagame::BUILD_KEY_MASK;
        }

        break;
    case 5:
        if (team) {
            team->marker = 0;
        }

        break;
    case 6:
        if (team) {
            toggle(team->fanfare_built_in, std::uint8_t{0});
        }

        break;
    case 7:
        if (team) {
            team->name = std::holds_alternative<wagame::RawName>(team->name) ? wagame::Name{wagame::CountedString<16>{}}
                                                                             : wagame::Name{wagame::RawName{}};
        }

        break;
    case 8:
        if (team) {
            team->alliance = static_cast<std::int8_t>((team->alliance + 1) % 7);
        }

        break;
    case 9:
        header.trailing.push_back(0x5A);
        break;
    case 10:
        ++header.prefix.size;
        break;
    case 11:
        header.prefix.times.push_back({0, wagame::TimestampKind::REDUB});
        break;
    case 12:
        ++header.prefix.peers;
        break;
    default:
        header.prefix.recorded_online = !header.prefix.recorded_online;
        break;
    }
}

inline void mutate_match(wagame::MatchSetup& match, std::size_t which) {
    auto& order = match.alliances.order;

    switch (which) {
    case 0:
        toggle(match.scheme.builtin, std::int8_t{0});
        break;
    case 1:
        toggle(match.local_slot, std::uint8_t{0});
        break;
    case 2:
        match.alliances.earlier_games = static_cast<std::uint16_t>(match.alliances.earlier_games == 0 ? 1 : 0);
        break;
    case 3:
        if (order) {
            toggle(order->worm_select, std::uint8_t{0});
        }

        break;
    case 4:
        if (order) {
            order->alliances.emplace_back();
        }

        break;
    case 5:
        if (order && !order->alliances.empty()) {
            toggle(order->alliances.front().stock, wagame::StockedWeapons{});
        }

        break;
    case 6:
        if (order && !order->alliances.empty()) {
            if (auto& stock = order->alliances.front().stock) {
                toggle(stock->weapons, std::array<std::uint8_t, 0x8E>{});
            }
        }

        break;
    case 7:
        for (auto& player : match.players) {
            if (player) {
                player->marker = 0;
                break;
            }
        }

        break;
    case 8:
        if (!match.scheme.data.empty()) {
            match.scheme.data.pop_back();
        }

        break;
    case 9:
        if (match.scheme.data.size() > 8) {
            match.scheme.data[8] = static_cast<std::uint8_t>(match.scheme.data[8] ^ 1U);
        }

        break;
    default:
        match.scheme.version =
            match.scheme.version == wagame::SchemeVersion::V1 ? wagame::SchemeVersion::V2 : wagame::SchemeVersion::V1;
        break;
    }
}

inline void mutate_mission(wagame::MissionSetup& mission, std::size_t which) {
    wagame::MissionState& state = mission.state;
    wagame::MissionWorm& worm = state.teams[0].worms[0];

    switch (which) {
    case 0:
        toggle(mission.winning_condition, std::int8_t{0});
        break;
    case 1:
        toggle(state.build_byte, std::uint8_t{0});
        break;
    case 2:
        if (!state.alliances.empty()) {
            state.alliances.pop_back();
        }

        break;
    case 3:
        toggle(worm.spawn, wagame::SpawnPoint{});
        break;
    case 4:
        worm.has_spawn = static_cast<std::uint8_t>(worm.has_spawn == 0 ? 1 : 0);
        break;
    case 5:
        if (!state.events.empty()) {
            auto& code = state.events.front().event.code;
            code = static_cast<wagame::EventCode>(std::to_underlying(code) + 1);
        }

        break;
    case 6:
        mission.player_names.emplace_back();
        break;
    case 7:
        state.sequence.push_back({.code = static_cast<wagame::EventCode>(255), .payload = std::monostate{}});
        break;
    case 8:
        ++state.lead;
        break;
    default:
        if (!state.sequence.empty()) {
            state.sequence.front().payload = std::monostate{};
        }

        break;
    }
}

}  // namespace header_mutations

inline constexpr std::size_t HEADER_MUTATION_COUNT = header_mutations::COMMON_COUNT + header_mutations::MATCH_COUNT;

// Change `which` (taken modulo header_mutation_count) of `header`. The ones
// past the common changes touch the setup; a mission has fewer of them, so
// two numbers can give it the same change.
inline wh::protocol::wagame::Header mutated(wh::protocol::wagame::Header header, std::size_t which) {
    namespace mutations = header_mutations;
    which %= HEADER_MUTATION_COUNT;

    if (which < mutations::COMMON_COUNT) {
        mutations::mutate_common(header, which);
        return header;
    }

    const std::size_t own = which - mutations::COMMON_COUNT;

    if (auto* match = std::get_if<wh::protocol::wagame::MatchSetup>(&header.setup)) {
        mutations::mutate_match(*match, own);
    } else if (auto* mission = std::get_if<wh::protocol::wagame::MissionSetup>(&header.setup)) {
        mutations::mutate_mission(*mission, own % mutations::MISSION_COUNT);
    }

    return header;
}

}  // namespace wh::protocol::test
