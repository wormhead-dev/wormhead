// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/online_request.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/maps/map.hh>
#include <wh/match_setup/wormhead_rules.hh>
#include <wh/sim/setup/next_round.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace wh::match_setup {

namespace {

namespace setup = sim::setup;

// The name is copied into 0x21 bytes and cut to fit.
constexpr std::size_t NAMED_MAP_NAME_SIZE = 0x20;
// Below this logic version WA.exe writes a team's names as their 17 bytes,
// from it counted.
constexpr std::int32_t COUNTED_NAMES_VERSION = 10;
constexpr std::size_t NAME_RECORD_SIZE = 17;
// The caps for each counted string WA.exe writes.
constexpr std::size_t LOCAL_NAME_CAP = 0x28;
constexpr std::size_t PLAYER_NAME_CAP = 0x10;
constexpr std::size_t PLAYER_INFO_CAP = 0x30;
constexpr std::size_t PLAYER_LEAGUE_CAP = 0x28;
constexpr std::size_t TEAM_NAME_CAP = 0x10;
constexpr std::size_t TEAM_PATH_CAP = 0x40;

// A player row.
namespace player {
constexpr std::size_t NAME = 0x00;
constexpr std::size_t INFO = 0x11;
constexpr std::size_t LEAGUE = 0x42;
constexpr std::size_t MACHINE = 0x6C;
constexpr std::size_t TEAM_COUNT = 0x6E;
constexpr std::size_t COUNTRY = 0x70;
constexpr std::size_t PRESENT = 0x74;
constexpr std::size_t LEAGUE_BYTE = 0x77;
}  // namespace player

// A team selector.
namespace team {
constexpr std::size_t PLAYER = 0x00;
constexpr std::size_t ALLIANCE = 0x01;
constexpr std::size_t WINS = 0x02;
constexpr std::size_t NAME = 0x03;
constexpr std::size_t SPEECH_BANK = 0x14;
constexpr std::size_t FANFARE = 0x55;
constexpr std::size_t SPEECH_FROM_DATA_ROOT = 0x96;
constexpr std::size_t FANFARE_BUILT_IN = 0x97;
constexpr std::size_t WORM_COUNT = 0x98;
constexpr std::size_t HANDICAP = 0x99;
constexpr std::size_t PASSIVE = 0x9A;
constexpr std::size_t WORM_NAMES = 0x9B;
constexpr std::size_t STORE_INDEX = 0x123;
constexpr std::size_t ACTIVE = 0x124;
constexpr std::size_t TEAM_WEAPON = 0x125;
constexpr std::size_t GRAVESTONE = 0x126;
constexpr std::size_t FLAG_PALETTE = 0x127;
constexpr std::size_t FLAG_PIXELS = 0x527;
constexpr std::size_t GRAVE_PALETTE = 0x67B;
constexpr std::size_t GRAVE_PIXELS = 0xA7B;
}  // namespace team

// A counted string: min(strlen, cap) bytes from the field's start. Every cap
// is below its field's width, so the bytes come from the field.
std::vector<std::uint8_t> counted(std::span<const std::uint8_t> record, std::size_t at, std::size_t cap) {
    const auto field = record.subspan(at, cap);
    return {field.begin(), std::ranges::find(field, std::uint8_t{0})};
}

std::vector<std::uint8_t> counted(const std::string& text, std::size_t cap) {
    const auto end = std::ranges::find(text, '\0');
    std::vector<std::uint8_t> bytes;
    for (auto letter = text.begin(); letter != end && bytes.size() < cap; ++letter) {
        bytes.push_back(static_cast<std::uint8_t>(*letter));
    }

    return bytes;
}

template <typename T>
T value_at(std::span<const std::uint8_t> record, std::size_t at) {
    std::uint32_t value = 0;

    for (std::size_t byte = 0; byte < sizeof(T); ++byte) {
        value |= static_cast<std::uint32_t>(record[at + byte]) << (8 * byte);
    }

    return static_cast<T>(static_cast<std::make_unsigned_t<T>>(value));
}

template <std::size_t Size>
std::array<std::uint8_t, Size> block_at(std::span<const std::uint8_t> record, std::size_t at) {
    std::array<std::uint8_t, Size> block{};
    std::ranges::copy(record.subspan(at, Size), block.begin());
    return block;
}

// One name of a team as WA.exe writes it and reads it back.
setup::TeamChoice::Name name_at(std::span<const std::uint8_t> record, std::size_t at, std::int32_t logic_version) {
    if (logic_version < COUNTED_NAMES_VERSION) {
        return block_at<NAME_RECORD_SIZE>(record, at);
    }

    return counted(record, at, TEAM_NAME_CAP);
}

// The slot WA.exe writes for a present row.
setup::PlayerChoice player_choice(const OnlinePlayer& row) {
    return {
        .name = counted(row, player::NAME, PLAYER_NAME_CAP),
        .info = counted(row, player::INFO, PLAYER_INFO_CAP),
        .league = counted(row, player::LEAGUE, PLAYER_LEAGUE_CAP),
        .machine = value_at<std::int16_t>(row, player::MACHINE),
        .team_count = row[player::TEAM_COUNT],
        .speech_country = value_at<std::uint32_t>(row, player::COUNTRY),
        .flames = static_cast<std::int8_t>(row[player::LEAGUE_BYTE]),
    };
}

// The selector WA.exe writes for an active team.
setup::TeamChoice team_choice(const OnlineTeam& selector, std::int32_t logic_version) {
    setup::TeamChoice choice{
        .player = static_cast<std::int8_t>(selector[team::PLAYER]),
        .alliance = static_cast<std::int8_t>(selector[team::ALLIANCE]),
        .wins = selector[team::WINS],
        .name = name_at(selector, team::NAME, logic_version),
        .worm_names = {},
        .speech_from_data_root = selector[team::SPEECH_FROM_DATA_ROOT] != 0,
        .speech_bank = counted(selector, team::SPEECH_BANK, TEAM_PATH_CAP),
        .fanfare_built_in = selector[team::FANFARE_BUILT_IN],
        .fanfare = counted(selector, team::FANFARE, TEAM_PATH_CAP),
        .worm_count = static_cast<std::int8_t>(selector[team::WORM_COUNT]),
        .handicap = static_cast<std::int8_t>(selector[team::HANDICAP]),
        .passive = selector[team::PASSIVE],
        .store_index = static_cast<std::int8_t>(selector[team::STORE_INDEX]),
        .team_weapon = static_cast<std::int8_t>(selector[team::TEAM_WEAPON]),
        .gravestone = static_cast<std::int8_t>(selector[team::GRAVESTONE]),
        .flag_palette = block_at<0x400>(selector, team::FLAG_PALETTE),
        .flag_pixels = block_at<0x154>(selector, team::FLAG_PIXELS),
        .grave_palette = block_at<0x400>(selector, team::GRAVE_PALETTE),
        .grave_pixels = block_at<0x300>(selector, team::GRAVE_PIXELS),
    };

    for (std::size_t worm = 0; worm < choice.worm_names.size(); ++worm) {
        choice.worm_names[worm] = name_at(selector, team::WORM_NAMES + (NAME_RECORD_SIZE * worm), logic_version);
    }

    return choice;
}

// Whether the round runs over a network. The original game's network is the
// host's connections to the other players who take part, so a host who plays
// alone has none and plays the round as one on this computer: without the
// Invisibility, with the turn's instant replay, and paused by the Escape menu.
// Its recording lists one player, and plays back the same way. A round with
// WORMHEAD rules has the network however many play, and its recording says so.
bool runs_over_network(const setup::MatchRequest& request) {
    const auto takes_part = [](const std::optional<setup::PlayerChoice>& player) { return player.has_value(); };
    return request.wormhead_rules.has_value() || std::ranges::count_if(request.players, takes_part) > 1;
}

}  // namespace

std::expected<OnlineRequest, setup::SetupStop> online_request(const OnlineChoices& choices,
                                                              const assets::BuiltinSchemes& builtins) {
    auto rules = wormhead_rules_for_match(choices.wormhead_rules);
    if (!rules) {
        return std::unexpected(rules.error());
    }

    setup::MatchRequest request;
    request.wormhead_rules = *rules;
    std::optional<assets::LandSource> land;
    std::uint32_t rolling_seed = choices.seed;

    if (!choices.map_name.empty()) {
        // A map of the library: kind -2, the start's seed and the name; WA.exe
        // builds it with the host's byte, which a replay derives from the
        // name.
        const std::string name = choices.map_name.substr(0, NAMED_MAP_NAME_SIZE);
        if (choices.map_flag != assets::named_map_cavern(name)) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED,
                                                    .detail = "a named map the host marks otherwise than its name"});
        }

        request.map = {.descriptor_kind = sim::MapKind::NAMED,
                       .seed = choices.seed,
                       .number = 0,
                       .name = counted(name, name.size())};
        land = assets::NamedMap{.name = name, .picture = {}, .rolling_seed = 0};
        // The loading dialog rolls the start's seed once as it builds the
        // land, before the match's start records it and draws the alliances
        // from it.
        rolling_seed = assets::roll_seed(choices.seed);
    } else {
        auto thm = assets::read_thm(choices.map_thm);
        if (!thm) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::REFUSED_BY_WA,
                                                    .detail = "WA.exe refuses the map's theme file"});
        }

        // The map file the host sent: kind 0, the land from its theme.
        land = std::move(*thm);
    }

    request.logic_version = choices.logic_version;
    // A live round: no recording's formats, build or time records, and no
    // network peers (the match's start clears the peer count).
    request.container_format = 0;
    request.header_format = 0;
    request.build = 0;
    request.recorded_online = false;
    request.peers = 0;
    request.plays_recording = false;
    request.scheme = choices.scheme;
    request.builtin_scheme = choices.builtin_scheme;

    if (request.builtin_scheme >= 0) {
        const auto file = builtins.file(request.builtin_scheme);
        request.builtin_resource.assign(file.begin(), file.end());
    }

    request.blood_default = choices.blood_default;
    request.rope_knock_default = choices.rope_knock_default;
    request.local_name = counted(choices.local_name, LOCAL_NAME_CAP);
    request.local_slot = choices.local_slot;

    for (std::size_t row = 0; row < ONLINE_PLAYER_ROWS; ++row) {
        if (choices.players[row][player::PRESENT] != 0) {
            request.players[row] = player_choice(choices.players[row]);
        }
    }

    bool any_team = false;

    for (std::size_t slot = 0; slot < ONLINE_TEAM_SLOTS; ++slot) {
        const OnlineTeam& selector = choices.teams[slot];
        if (selector[team::ACTIVE] == 0) {
            continue;
        }

        if (static_cast<std::int8_t>(selector[team::PLAYER]) < 0) {
            return std::unexpected(setup::SetupStop{setup::SetupBlocker::COMPUTER_TEAM, "a computer team"});
        }

        request.teams[slot] = team_choice(selector, choices.logic_version);
        any_team = true;
    }

    // WA.exe throws -2 for a round without a team.
    if (!any_team) {
        return std::unexpected(
            setup::SetupStop{.blocker = setup::SetupBlocker::REFUSED_BY_WA, .detail = "a round without a team"});
    }

    // The match's first round: the alliances' order is drawn.
    request.alliances = {};
    request.rolling_seed = rolling_seed;
    request.host = choices.host;
    request.host.from_wormnet = choices.from_wormnet;
    request.host.network = runs_over_network(request);
    return OnlineRequest{.live = {.request = std::move(request), .land = std::move(*land)}, .menu = {}};
}

std::expected<OnlineRequest, setup::SetupStop> next_online_request(const OnlineChoices& choices,
                                                                   const assets::BuiltinSchemes& builtins,
                                                                   const setup::MatchRequest& counted,
                                                                   const setup::PreMatch& launched,
                                                                   const sim::RoundResults& results) {
    auto fresh = online_request(choices, builtins);
    if (!fresh) {
        return fresh;
    }

    setup::MatchRequest next = setup::next_round_request(counted, launched, results, fresh->live.request);
    next.map = fresh->live.request.map;
    next.rolling_seed = fresh->live.request.rolling_seed;
    next.logic_version = choices.logic_version;
    // The others may all have left since the round before.
    next.host.network = runs_over_network(next);
    // next_round_request kept the counted round's WORMHEAD rules; the
    // effective round still has to pass this build's gate.
    if (next.wormhead_rules) {
        if (const auto stop = playable_wormhead_rules(*next.wormhead_rules)) {
            return std::unexpected(*stop);
        }
    }

    fresh->live.request = std::move(next);
    return fresh;
}

}  // namespace wh::match_setup
