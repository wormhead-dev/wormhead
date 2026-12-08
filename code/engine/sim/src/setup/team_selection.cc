// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/team_selection.hh>

#include <algorithm>
#include <cstddef>
#include <utility>
#include <variant>

namespace wh::sim::setup {

namespace {

constexpr std::uint32_t SHORT_RECORD_TAG = 0x4096F86B;
constexpr std::uint32_t ENTRY_RECORD_TAG = 0x697EE15E;
constexpr std::size_t ENTRIES_START = 5;
// A record is at most 48 bytes and its terminator; the game copies it into a
// larger space, which a walk that lands on the record's end never reads
// past.
constexpr std::size_t RECORD_BUFFER_SIZE = 64;

// The scheme bytes the roster reads, by offset.
constexpr std::size_t SCHEME_ARTILLERY_MODE = 0x06;
constexpr std::size_t SCHEME_WORM_ENERGY = 0x15;

// No version applies: the participant plays the version WA.exe
// assumes.
constexpr std::int32_t ASSUMED_VERSION = 44;
constexpr std::int32_t STANDARD_BUILD = 29;

using Field = std::array<std::uint8_t, 17>;

std::uint32_t dword_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint32_t>(bytes[at]) | static_cast<std::uint32_t>(bytes[at + 1]) << 8 |
           static_cast<std::uint32_t>(bytes[at + 2]) << 16 | static_cast<std::uint32_t>(bytes[at + 3]) << 24;
}

std::uint16_t word_at(std::span<const std::uint8_t> bytes, std::size_t at) {
    return static_cast<std::uint16_t>(bytes[at] | bytes[at + 1] << 8);
}

// A signed length byte added to an unsigned position, as WA.exe's walks do.
std::size_t step(std::size_t position, std::uint8_t length, std::size_t extra) {
    return position + static_cast<std::size_t>(static_cast<std::ptrdiff_t>(static_cast<std::int8_t>(length))) + extra;
}

// The record copied up to and with its terminator, the
// delimiters from position 4 zeroed. Nothing when the walk runs forever
// (it comes back to a zeroed delimiter); otherwise whether it ended on the
// record's end.
std::optional<bool> decompose(std::span<std::uint8_t> buffer, std::size_t length) {
    std::size_t position = 4;
    while (position < length) {
        const std::uint8_t delimiter = buffer[position];
        if (delimiter == 0) {
            return std::nullopt;
        }

        buffer[position] = 0;
        position = step(position, delimiter, 0);
    }

    return position == length;
}

// Tag 2: a byte or a word, kept when below 9.
void read_message_set(VersionRecord& record, std::span<const std::uint8_t> buffer, std::size_t data, std::int8_t size) {
    std::optional<std::uint32_t> set;

    if (size == 1) {
        set = buffer[data];
    } else if (size == 2) {
        set = word_at(buffer, data);
    }

    if (set && *set < 9) {
        record.message_set = static_cast<std::int32_t>(*set);
    }
}

void read_entry(VersionRecord& record, std::span<const std::uint8_t> buffer, std::size_t position) {
    const auto size = static_cast<std::int8_t>(buffer[position]);
    const std::size_t data = position + 2;

    switch (static_cast<std::int8_t>(buffer[position + 1])) {
    case 0:
        if (size == 2) {
            record.build = static_cast<std::int16_t>(word_at(buffer, data));
        } else if (size == 4) {
            record.build = static_cast<std::int32_t>(dword_at(buffer, data));
        }

        break;
    case 1:
        if (size == 2) {
            record.tag_1 = word_at(buffer, data);
        }

        break;
    case 2:
        read_message_set(record, buffer, data, size);
        break;
    case 3:
        if (size == 2) {
            record.version = static_cast<std::int16_t>(word_at(buffer, data));
        } else if (size == 4) {
            record.version = static_cast<std::int32_t>(dword_at(buffer, data));
        }

        break;
    case 4:
        if (size == 4) {
            record.flags = dword_at(buffer, data) ^ 0xD25899A7;
        }

        break;
    case 5:
        if (size == 4) {
            record.scheme_id = {dword_at(buffer, data) ^ 0x15E3986B, 0};
        } else if (size == 8) {
            record.scheme_id = {dword_at(buffer, data) ^ 0x14021830, dword_at(buffer, data + 4) ^ 0x59E651EB};
        }

        break;
    default:
        break;
    }
}

// The 17-byte field the worker fills with a name: the raw bytes, or the
// counted bytes and zeros.
Field field_of(const TeamChoice::Name& name) {
    Field field{};
    std::visit(
        [&](const auto& form) {
            const std::size_t size = std::min(form.size(), field.size());
            std::copy_n(form.begin(), size, field.begin());
        },
        name);
    return field;
}

Field counted_field(std::span<const std::uint8_t> counted) {
    Field field{};
    std::copy_n(counted.begin(), std::min(counted.size(), field.size() - 1), field.begin());
    return field;
}

// A name into a 17-byte block field: below logic version 10 all 17 bytes,
// from 10 strncpy's 16, which stops at the first NUL and pads with zeros.
void copy_name(std::span<std::uint8_t, 17> to, const Field& from, bool raw) {
    if (raw) {
        std::ranges::copy(from, to.begin());
        return;
    }

    const auto end = std::find(from.begin(), from.begin() + 16, std::uint8_t{0});
    std::fill(std::copy(from.begin(), end, to.begin()), to.begin() + 16, std::uint8_t{0});
}

// A palette of 256 RGBX entries as 256 RGB triples.
void copy_palette(std::span<std::uint8_t> to, const std::array<std::uint8_t, 0x400>& from) {
    for (std::size_t colour = 0; colour < 256; ++colour) {
        std::copy_n(from.begin() + static_cast<std::ptrdiff_t>(4 * colour), 3,
                    to.begin() + static_cast<std::ptrdiff_t>(3 * colour));
    }
}

// The alliance count for each alliance: how many have a team.
std::uint8_t alliances_in_use(const MatchRequest& request) {
    std::uint8_t count = 0;

    for (std::int8_t alliance = 0; alliance < 6; ++alliance) {
        if (std::ranges::any_of(request.teams, [&](const auto& team) { return team && team->alliance == alliance; })) {
            ++count;
        }
    }

    return count;
}

// SettingsBlock::standard_participants: set from the first participant's
// record when it names no scheme and is the short form's default or build 29
// with message set 1, and kept by a later participant only while its record
// is not the standard layout.
void note_standard_participant(SettingsBlock& settings, const VersionRecord& record, bool first) {
    if (!first) {
        settings.standard_participants &= record.standard_layout ? 0 : 1;
        return;
    }

    // With no scheme id the id's words, which the game compares, are 0.
    bool standard = false;

    if (record.scheme_id == std::array<std::uint32_t, 2>{}) {
        if (record.build == -1) {
            standard = record.message_set == -1 && record.tag_1 == 0;
        } else {
            standard = record.build == STANDARD_BUILD && record.message_set == 1 && record.tag_1 != 0;
        }
    }

    settings.standard_participants = standard ? 1 : 0;
}

}  // namespace

std::optional<VersionRecord> parse_version_record(std::span<const std::uint8_t> record) {
    VersionRecord parsed;
    std::array<std::uint8_t, RECORD_BUFFER_SIZE> buffer{};
    std::copy_n(record.begin(), std::min(record.size(), buffer.size() - 1), buffer.begin());
    const std::uint32_t tag = dword_at(buffer, 0);
    if (tag == SHORT_RECORD_TAG) {
        parsed.build = buffer[4];
        return parsed;
    }

    if (tag != ENTRY_RECORD_TAG) {
        return parsed;
    }

    const auto length = static_cast<std::size_t>(std::ranges::find(buffer, std::uint8_t{0}) - buffer.begin());
    const auto decomposed = decompose(buffer, length);
    if (!decomposed) {
        return std::nullopt;
    }

    if (!*decomposed) {
        return parsed;
    }

    // The entries must end on the record's end; a walk longer than the
    // record has come back to an entry already walked.
    std::size_t position = ENTRIES_START;
    for (std::size_t walked = 0; position < length; ++walked) {
        if (walked > length) {
            return std::nullopt;
        }

        position = step(position, buffer[position], 2);
    }

    if (position != length) {
        return parsed;
    }

    parsed.standard_layout = length >= 0x11 && word_at(buffer, 5) == 0x0304 && word_at(buffer, 11) == 0x0404;

    for (position = ENTRIES_START; position < length; position = step(position, buffer[position], 2)) {
        read_entry(parsed, buffer, position);
    }

    return parsed;
}

std::expected<void, SetupStop> build_teams_and_scheme(const MatchRequest& request, PreMatch& match) {
    SettingsBlock& settings = match.settings;

    // WA.exe indexes its six alliances, its players and a team's eight worms
    // with the team's numbers unchecked; past them it reads what follows.
    for (const auto& team : request.teams) {
        if (team && (team->alliance < 0 || std::cmp_greater_equal(team->alliance, settings.alliances.size()) ||
                     std::cmp_greater_equal(team->player, request.players.size()) || team->worm_count < 0 ||
                     std::cmp_greater(team->worm_count, team->worm_names.size()))) {
            return std::unexpected(
                SetupStop{SetupBlocker::UNPORTED, "a team's alliance, player or worms past WA.exe's tables"});
        }
    }

    const bool raw_names = !Rules{request.logic_version}.team_names_parsed();
    settings.local_player = -1;
    settings.local_participant = -1;
    settings.alliance_count = alliances_in_use(request);
    const auto present = [](const auto& slots) {
        return static_cast<std::uint8_t>(
            std::ranges::count_if(slots, [](const auto& slot) { return slot.has_value(); }));
    };
    settings.participant_count = present(request.players);
    settings.team_count = present(request.teams);

    std::array<std::uint8_t, 13> participant_of_slot{};
    std::size_t participant = 0;

    for (std::size_t slot = 0; slot < request.players.size(); ++slot) {
        const auto& player = request.players[slot];
        if (!player) {
            continue;
        }

        participant_of_slot[slot] = static_cast<std::uint8_t>(participant);

        if (slot == request.local_slot) {
            settings.local_player = static_cast<std::int8_t>(participant);
            settings.local_participant = static_cast<std::int8_t>(participant);
        }

        settings.participant_slots[participant] = static_cast<std::int32_t>(slot);
        Participant& record = settings.participants[participant];
        copy_name(record.name, counted_field(player->name), raw_names);
        std::ranges::fill(record.version_text, std::uint8_t{0});
        std::copy_n(player->info.begin(), std::min(player->info.size(), record.version_text.size() - 1),
                    record.version_text.begin());
        const auto parsed = parse_version_record(record.version_text);
        if (!parsed) {
            return std::unexpected(SetupStop{SetupBlocker::UNPORTED, "a version record WA.exe walks forever"});
        }

        std::int32_t version = parsed->version;
        if (version == std::numeric_limits<std::int32_t>::min()) {
            version = parsed->build < 0 ? request.logic_version : ASSUMED_VERSION;
        }

        record.engine_version = version;
        record.build = parsed->build;
        record.message_set = parsed->message_set;
        note_standard_participant(settings, *parsed, participant == 0);
        ++participant;
    }

    if (participant == 0) {
        settings.local_player = 0;
        settings.local_participant = 0;
    }

    std::array<std::int8_t, 6> alliance_number{-1, -1, -1, -1, -1, -1};
    std::int8_t alliances_seen = 0;
    std::size_t roster_index = 0;

    for (std::size_t slot = 0; slot < request.teams.size(); ++slot) {
        const auto& team = request.teams[slot];
        if (!team) {
            continue;
        }

        RosterRecord& roster = settings.roster[roster_index];

        settings.roster_selectors[roster_index] = static_cast<std::int32_t>(slot);

        roster.player = team->player >= 0
                            ? static_cast<std::int8_t>(participant_of_slot[static_cast<std::size_t>(team->player)])
                            : team->player;
        roster.grave = std::int32_t{team->gravestone} + 1;
        copy_palette(roster.grave_palette, team->grave_palette);
        std::ranges::copy(team->grave_pixels, roster.grave_pixels.begin());
        std::int8_t& number = alliance_number[static_cast<std::size_t>(team->alliance)];
        if (number < 0) {
            number = alliances_seen++;
        }

        roster.flames = 0;
        if (team->player >= 0 && request.host.from_wormnet) {
            const auto& owner = request.players[static_cast<std::size_t>(team->player)];
            roster.flames = owner ? owner->flames : 0;
        }

        roster.alliance = number;
        roster.passive = team->passive;
        roster.speech_bank = static_cast<std::uint8_t>(team->alliance);
        roster.wins = team->wins;
        copy_palette(roster.flag_palette, team->flag_palette);
        std::ranges::copy(team->flag_pixels, roster.flag_pixels.begin());
        copy_name(roster.name, field_of(team->name), raw_names);
        const std::uint8_t energy = match.scheme[SCHEME_WORM_ENERGY];
        // Energy * handicap * 25 / 100, truncated, plus the energy, as a
        // word.
        const std::int32_t bonus = std::int32_t{team->handicap} * energy * 25 / 100;

        for (std::size_t index = 0; index < roster.worms.size(); ++index) {
            RosterWorm& worm = roster.worms[index];
            worm.health = static_cast<std::uint16_t>(bonus + energy);
            copy_name(worm.name, field_of(team->worm_names[index]), raw_names);
            worm.unused_1 = {};
            worm.artillery = match.scheme[SCHEME_ARTILLERY_MODE];
            worm.unused_2 = 0;
            worm.poison = 0;
            worm.has_start = 0;
            worm.start_x = 0;
            worm.start_y = 0;
        }

        roster.worm_count = static_cast<std::uint8_t>(team->worm_count);
        ++roster_index;
    }

    return {};
}

}  // namespace wh::sim::setup
