// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/alliance_order.hh>

#include <wh/math/rand_generator.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace wh::sim::setup {

namespace {

// srand(seed); (rand << 16) + rand.
std::uint32_t roll(std::uint32_t seed) {
    math::RandGenerator random(seed);
    const auto high = static_cast<std::uint32_t>(random.next()) << 16;
    return high + static_cast<std::uint32_t>(random.next());
}

// Header format 12 adds the worm select after the order.
constexpr std::uint16_t WORM_SELECT_FORMAT = 12;

}  // namespace

void draw_alliances(PreMatch& match) {
    SettingsBlock& settings = match.settings;
    const std::uint8_t alliances = settings.alliance_count;
    const std::uint32_t seed = match.rolling_seed;
    match.rolling_seed = roll(seed);
    settings.first_alliance = static_cast<std::int8_t>(seed % alliances);

    for (std::uint8_t alliance = 0; alliance < alliances; ++alliance) {
        const auto teams = static_cast<std::uint32_t>(
            std::count_if(settings.roster.begin(), settings.roster.begin() + settings.team_count,
                          [&](const RosterRecord& record) { return record.alliance == alliance; }));
        if (teams == 0) {
            continue;
        }

        const std::uint32_t pick = match.rolling_seed;
        match.rolling_seed = roll(pick);
        settings.alliances[alliance].opening_team = static_cast<std::int8_t>(pick % teams);
    }
}

void apply_alliance_order(const MatchRequest& request, PreMatch& match) {
    const AllianceChoice& choice = request.alliances;
    match.earlier_games = choice.mode;

    if (choice.mode == 0) {
        draw_alliances(match);
        return;
    }

    if (choice.mode == 0xFFFF) {
        draw_alliances(match);
    }

    SettingsBlock& settings = match.settings;
    settings.first_alliance = choice.lead;
    const std::size_t read = std::min<std::size_t>(choice.entries.size(), settings.alliance_count);
    for (std::size_t alliance = 0; alliance < read; ++alliance) {
        const AllianceChoice::Entry& entry = choice.entries[alliance];
        settings.alliances[alliance].opening_team = entry.first_team;

        if (entry.stocked_weapons) {
            match.stocked_weapons[alliance] = *entry.stocked_weapons;
        }
    }

    if (choice.worm_select && request.header_format >= WORM_SELECT_FORMAT &&
        Rules{request.logic_version}.request_sets_worm_select() && match.scheme[0x09] != 0) {
        settings.worm_select = *choice.worm_select;
    }
}

void roll_match_seed(PreMatch& match) {
    match.settings.match_seed = match.rolling_seed;
    match.rolling_seed = roll(match.rolling_seed);
}

}  // namespace wh::sim::setup
