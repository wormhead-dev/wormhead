// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_setup/live_request.hh>

#include <wh/assets/game_files/builtin_schemes.hh>
#include <wh/assets/game_files/scheme.hh>
#include <wh/assets/maps/map.hh>
#include <wh/match_setup/wormhead_rules.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wh::match_setup {

namespace {

namespace setup = sim::setup;

// The name is copied into 0x21 bytes and cut to fit.
constexpr std::size_t NAMED_MAP_NAME_SIZE = 0x20;

void put_dword(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes.push_back(static_cast<std::uint8_t>(value >> (8 * byte)));
    }
}

// A store name or path as the match setup copies it from logic version 10 (16
// bytes at most) and WA.exe writes it (up to its first NUL).
std::vector<std::uint8_t> text_bytes(const std::string& text) {
    std::vector<std::uint8_t> bytes(text.size());
    std::ranges::transform(text, bytes.begin(), [](char byte) { return static_cast<std::uint8_t>(byte); });
    return bytes;
}

template <std::size_t Width, std::size_t Height>
void copy_picture(const assets::TeamPicture<Width, Height>& picture, std::span<std::uint8_t> palette,
                  std::span<std::uint8_t> pixels) {
    for (std::size_t index = 0; index < picture.palette.size(); ++index) {
        const assets::TeamPaletteEntry& entry = picture.palette[index];
        palette[(index * 4) + 0] = entry.colour.red;
        palette[(index * 4) + 1] = entry.colour.green;
        palette[(index * 4) + 2] = entry.colour.blue;
        palette[(index * 4) + 3] = entry.unused;
    }

    std::ranges::copy(picture.pixels, pixels.begin());
}

}  // namespace

setup::TeamChoice live_team(const LiveTeam& lobby) {
    const assets::Team& team = lobby.team;
    setup::TeamChoice choice{
        .player = team.lobby_player(),
        .alliance = lobby.alliance,
        .wins = 0,
        .name = text_bytes(assets::team_text(team.name)),
        .worm_names = {},
        .speech_from_data_root = team.speech_bank_built_in != 0,
        .speech_bank = text_bytes(assets::team_text(team.speech_bank)),
        .fanfare_built_in = team.fanfare_built_in,
        .fanfare = text_bytes(assets::team_text(team.fanfare)),
        .worm_count = lobby.worm_count,
        .handicap = lobby.handicap,
        .passive = 0,
        .store_index = lobby.store_index,
        .team_weapon = static_cast<std::int8_t>(team.team_weapon),
        .gravestone = team.grave,
        .flag_palette = {},
        .flag_pixels = {},
        .grave_palette = {},
        .grave_pixels = {},
    };
    std::ranges::transform(team.worm_names, choice.worm_names.begin(), [](const assets::TeamName& name) {
        return setup::TeamChoice::Name{text_bytes(assets::team_text(name))};
    });
    copy_picture(team.flag, choice.flag_palette, choice.flag_pixels);

    // The store's record holds a grave picture only for an own grave, or one
    // kept from an own grave the editor changed to one of the game's.
    if (team.custom_grave) {
        copy_picture(team.custom_grave->picture, choice.grave_palette, choice.grave_pixels);
    }

    return choice;
}

std::expected<LiveRequest, setup::SetupStop> live_request(const LiveChoices& choices,
                                                          const assets::BuiltinSchemes& builtins) {
    if (choices.teams.empty() || choices.teams.size() > LIVE_TEAM_SLOTS) {
        return std::unexpected(
            setup::SetupStop{.blocker = setup::SetupBlocker::UNPORTED, .detail = "an offline match of 1 to 6 teams"});
    }

    auto rules = wormhead_rules_for_match(choices.wormhead_rules);
    if (!rules) {
        return std::unexpected(rules.error());
    }

    setup::MatchRequest request;
    request.wormhead_rules = *rules;
    std::optional<assets::LandSource> land;

    if (choices.named_map) {
        // An image landscape: kind -2, the rolling seed and the name; the land
        // is the library's picture of it.
        const std::string name = choices.named_map->substr(0, NAMED_MAP_NAME_SIZE);
        request.map = {.descriptor_kind = sim::MapKind::NAMED,
                       .seed = choices.rolling_seed,
                       .number = 0,
                       .name = text_bytes(name)};
        land = assets::NamedMap{.name = name, .picture = {}, .rolling_seed = 0};
    } else {
        auto thm = assets::read_thm(choices.map_thm);
        if (!thm) {
            return std::unexpected(setup::SetupStop{.blocker = setup::SetupBlocker::REFUSED_BY_WA,
                                                    .detail = "WA.exe refuses the map's theme file"});
        }

        // A map the screen built: kind 0, the land from its theme.
        land = std::move(*thm);
    }

    request.logic_version = LIVE_LOGIC_VERSION;
    // A live match: no recording's formats, build or time records, which only
    // a played recording holds; a fresh process holds 0.
    request.container_format = 0;
    request.header_format = 0;
    request.build = 0;
    request.plays_recording = false;
    request.scheme = choices.scheme;
    request.builtin_scheme = choices.builtin_scheme;

    if (request.builtin_scheme >= 0) {
        const auto file = builtins.file(request.builtin_scheme);
        request.builtin_resource.assign(file.begin(), file.end());
    }

    request.blood_default = choices.blood_default;
    request.rope_knock_default = choices.rope_knock_default;
    // No player slots, and this machine's slot 0.
    request.local_slot = 0;

    for (std::size_t slot = 0; slot < choices.teams.size(); ++slot) {
        if (choices.teams[slot].team.lobby_player() < 0) {
            return std::unexpected(setup::SetupStop{setup::SetupBlocker::COMPUTER_TEAM, "a computer team"});
        }

        request.teams[slot] = live_team(choices.teams[slot]);
    }

    // The first game of the match: the alliances' order is drawn.
    request.alliances = {};
    request.rolling_seed = choices.rolling_seed;
    request.host = choices.host;
    return LiveRequest{.request = std::move(request), .land = std::move(*land)};
}

std::uint32_t named_map_seed(const filesystem::GameFolder& folder, std::string_view name, std::uint32_t random) {
    // A table that does not open leaves `random` the seed.
    const std::vector<std::uint8_t> table =
        folder.read(assets::imgholes_path(name)).value_or(std::vector<std::uint8_t>{});
    return assets::pick_image_map_seed(table, random).seed;
}

std::vector<std::uint8_t> recorded_map_block(const setup::MatchRequest::MapRequest& map) {
    std::vector<std::uint8_t> block;
    put_dword(block, static_cast<std::uint32_t>(std::to_underlying(map.descriptor_kind)));
    put_dword(block, map.seed);

    if (sim::numbered_map(map.descriptor_kind)) {
        put_dword(block, static_cast<std::uint32_t>(map.number));
    } else if (map.descriptor_kind == sim::MapKind::NAMED) {
        // WA.exe writes its bytes up to the first NUL.
        block.insert(block.end(), map.name.begin(), std::ranges::find(map.name, std::uint8_t{0}));
    }

    return block;
}

}  // namespace wh::match_setup
