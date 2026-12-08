// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/teams/teams_seen.hh>

namespace wh::renderer::match_view {

namespace {

// Thirteen players' masks.
constexpr std::size_t PLAYER_MASKS = 13;
constexpr std::int32_t MARKER_BASE = 0x10;
// The "listed" scratch: a byte a colour, eight of them.
constexpr std::size_t LISTED_COLOURS = 8;
constexpr std::uint32_t SHIFT_MASK = 31;

// A shift by a count held in a variable: the count taken modulo 32.
std::uint32_t colour_bit(std::uint8_t colour) { return 1U << (colour & SHIFT_MASK); }

}  // namespace

TeamsSeen teams_seen(const sim::SettingsBlock& settings) {
    std::array<std::uint32_t, PLAYER_MASKS> masks{};
    const std::size_t teams = settings.team_count;

    if (settings.participant_count != 0) {
        for (std::size_t team = 0; team < teams; ++team) {
            const sim::RosterRecord& roster = settings.roster.at(team);
            if (roster.player >= 0) {
                masks.at(static_cast<std::size_t>(roster.player)) |= colour_bit(roster.speech_bank);
            }
        }
    }

    TeamsSeen result;
    std::array<bool, LISTED_COLOURS> listed{};
    const bool playing_back = settings.plays_recording != 0;
    const std::uint32_t local_mask = masks.at(static_cast<std::size_t>(settings.local_player));
    result.local_mask = local_mask;

    for (std::size_t team = 0; team < teams; ++team) {
        const sim::RosterRecord& roster = settings.roster.at(team);
        if (roster.player < 0) {
            result.seen.at(team + 1) = playing_back;
            continue;
        }

        const std::uint32_t tested = sim::Rules{settings.logic_version}.teams_seen_by_colour()
                                         ? colour_bit(roster.speech_bank)
                                         : masks.at(static_cast<std::size_t>(roster.player));
        if (settings.participant_count == 0 || playing_back || (tested & local_mask) != 0) {
            result.seen.at(team + 1) = true;
        }

        if (roster.player != settings.local_player && !listed.at(roster.speech_bank) &&
            (colour_bit(roster.speech_bank) & local_mask) != 0) {
            result.allied_markers.push_back(roster.speech_bank + MARKER_BASE);
            listed.at(roster.speech_bank) = true;
        }
    }

    return result;
}

}  // namespace wh::renderer::match_view
