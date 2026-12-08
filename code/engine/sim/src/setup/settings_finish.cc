// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/settings_finish.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>

namespace wh::sim::setup {

namespace {

constexpr std::size_t NUCLEAR_BOMB = 55;
constexpr std::int16_t SEALED_DELAY = 99;

// The participants the flags look at, and the local one when the
// recording is played.
std::span<const Participant> participants(const SettingsBlock& settings) {
    return std::span(settings.participants).first(settings.participant_count);
}

std::optional<Participant> local(const SettingsBlock& settings) {
    if (settings.plays_recording == 0 || settings.local_participant < 0) {
        return std::nullopt;
    }

    return settings.participants[static_cast<std::size_t>(settings.local_participant)];
}

// Whether the majority of the participants below `newest` (by build) pass
// `test`, the first participant deciding alone when it is below `newest`;
// `strict` asks for more passing than failing, otherwise at least as many.
using Test = bool (*)(const Participant&);

bool vote(const SettingsBlock& settings, std::int32_t newest, Test test, bool strict) {
    const auto all = participants(settings);
    if (all.front().build < newest) {
        return test(all.front());
    }

    std::uint32_t passing = 0;
    std::uint32_t failing = 0;

    for (const Participant& participant : all) {
        if (participant.build >= newest) {
            continue;
        }

        if (test(participant)) {
            ++passing;
        } else {
            ++failing;
        }
    }

    return strict ? passing > failing : passing >= failing;
}

// Whether the recording had the Nuclear Bomb sealed for 99 turns. Nothing
// when the function goes straight to the flags.
std::optional<bool> nuclear_bomb_sealed(const SettingsBlock& settings) {
    constexpr std::int32_t NEWEST = 1003;
    const Test old = [](const Participant& participant) {
        return participant.build >= 0 || participant.engine_version >= -2;
    };

    if (!Rules{settings.logic_version}.nuclear_bomb_seal_unvoted()) {
        if (settings.participant_count != 0) {
            if (const auto mine = local(settings); mine && mine->build < NEWEST) {
                if (!old(*mine)) {
                    return std::nullopt;
                }
            } else if (!vote(settings, NEWEST, old, true)) {
                return std::nullopt;
            }
        } else if (settings.plays_recording == 0 || settings.build >= NEWEST) {
            return std::nullopt;
        }

        return true;
    }

    if (settings.win_condition != WinCondition::LAST_ALLIANCE) {
        return settings.plays_recording != 0 && static_cast<std::uint32_t>(settings.build - NEWEST) < 0x48;
    }

    return true;
}

}  // namespace

void finish_settings(const MapChoice& map, PreMatch& match) {
    match.settings.indestructible_border = map.indestructible_border ? 1 : 0;
    fix_team_flags(match);
}

void fix_team_flags(PreMatch& match) {
    SettingsBlock& settings = match.settings;
    if (const auto sealed = nuclear_bomb_sealed(settings)) {
        if (settings.indestructible_border == 1 && *sealed) {
            for (AllianceRow& row : settings.alliances) {
                row.delays[NUCLEAR_BOMB] = SEALED_DELAY;
            }
        } else if (settings.participant_count != 0 || settings.win_condition != WinCondition::LAST_ALLIANCE) {
            for (AllianceRow& row : settings.alliances) {
                if (row.delays[NUCLEAR_BOMB] == SEALED_DELAY) {
                    row.delays[NUCLEAR_BOMB] = 0;
                }
            }
        }
    }

    // SettingsBlock::launch_flags[0] from build 47 below logic 78.
    constexpr std::int32_t NEWEST = 1003;
    bool current = true;

    if (!Rules{settings.logic_version}.launch_flags_unvoted()) {
        if (settings.participant_count != 0) {
            const Test from_47 = [](const Participant& participant) { return participant.build >= 47; };
            current = vote(settings, NEWEST, from_47, false);

            if (const auto mine = local(settings); mine && mine->build < NEWEST) {
                current = from_47(*mine);
            }
        } else {
            current = settings.plays_recording == 0 || settings.build >= 47;
        }
    }

    settings.launch_flags[0] = current ? 1 : 0;
    settings.launch_flags[1] = current && settings.rounds_to_win == 0 ? 1 : 0;

    // SettingsBlock::weapon_drop_flags_hidden for logic 301..307 from build
    // 450.
    constexpr std::int32_t NEWEST_DROP = 1026;
    bool hidden = false;

    if (Rules{settings.logic_version}.hidden_drops_voted()) {
        const Test drops_hidden = [](const Participant& participant) {
            return participant.build == 450 && static_cast<std::uint32_t>(participant.engine_version - 301) <= 6;
        };

        if (settings.participant_count != 0) {
            hidden = vote(settings, NEWEST_DROP, drops_hidden, true);

            if (const auto mine = local(settings); mine && mine->build < NEWEST_DROP) {
                hidden = drops_hidden(*mine);
            }
        } else {
            hidden = settings.build == 450;
        }
    }

    settings.weapon_drop_flags_hidden = hidden ? 1 : 0;
}

}  // namespace wh::sim::setup
