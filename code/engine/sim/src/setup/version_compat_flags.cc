// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/setup/version_compat_flags.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>

namespace wh::sim::setup {

namespace {

// The builds and versions the flags cut at; every comparison with them is
// signed.
constexpr std::int32_t RULES_FOR_BUILD_560_UNTIL = 343;  // logic version
constexpr std::int32_t BUILD_560 = 560;
constexpr std::int32_t BUILD_1003 = 1003;
constexpr std::int32_t SELECT_WORM_RULES_UNTIL = -2;  // logic version
constexpr std::int32_t NAMED_VERSION_33 = 33;
// Build - 560 below 0x23B, unsigned.
constexpr std::uint32_t BUILDS_560_TO_1130 = 1130 - 560 + 1;

// What a participant record's version says.
struct RecordVersion {
    std::int32_t engine_version = 0;
    std::int32_t build = 0;
};

// The participant count is a byte and the local participant a signed byte,
// and WA.exe indexes the 13 records with them unchecked, so a record is
// read from the block's bytes, where an index past the records reads what
// follows them.
class Records {
public:
    explicit Records(const SettingsBlock& settings) : bytes_(bytes_of(settings)) {}

    [[nodiscard]] RecordVersion at(std::size_t index) const {
        const std::size_t record = offsetof(SettingsBlock, participants) + sizeof(Participant) * index;
        return {.engine_version = dword(record + offsetof(Participant, engine_version)),
                .build = dword(record + offsetof(Participant, build))};
    }

private:
    [[nodiscard]] std::int32_t dword(std::size_t offset) const {
        std::int32_t value = 0;
        std::memcpy(&value, std::span(bytes_).subspan(offset, sizeof(value)).data(), sizeof(value));
        return value;
    }

    std::array<std::uint8_t, sizeof(SettingsBlock)> bytes_;
};

// A record below the cut that names a build, or a version from the cut's on.
bool keeps_old_rules(RecordVersion record, std::int32_t version_cut) {
    return record.build >= 0 || record.engine_version >= version_cut;
}

// Offline playback: an old build, or a header format that only those
// builds wrote: 10 from logic 33, or 11..15.
bool recording_from_old_builds(const SettingsBlock& settings) {
    if (static_cast<std::uint32_t>(settings.build) < static_cast<std::uint32_t>(BUILD_560)) {
        return true;
    }

    if (settings.header_format == 10) {
        return settings.logic_version >= NAMED_VERSION_33;
    }

    return settings.header_format > 10 && settings.header_format < 16;
}

// The local participant's record when it names neither: as offline, but
// formats 11..15 count only without peers (SettingsBlock::peers).
bool local_header_keeps_old_rules(const SettingsBlock& settings) {
    if (settings.header_format == 10) {
        return settings.logic_version >= NAMED_VERSION_33;
    }

    return settings.header_format > 10 && settings.header_format < 16 && settings.peers == 0;
}

// The vote over the records below the cut: how many keep the old rules
// and how many do not.
struct Vote {
    std::uint32_t keep = 0;
    std::uint32_t drop = 0;
};

Vote vote(const Records& records, std::size_t count, std::int32_t build_cut, std::int32_t version_cut) {
    Vote result;

    for (std::size_t index = 0; index < count; ++index) {
        const RecordVersion record = records.at(index);
        if (record.build >= build_cut) {
            continue;
        }

        if (keeps_old_rules(record, version_cut)) {
            ++result.keep;
        } else {
            ++result.drop;
        }
    }

    return result;
}

bool peers_below_build_560(const SettingsBlock& settings, const Records& records, bool playback) {
    if (settings.logic_version >= RULES_FOR_BUILD_560_UNTIL) {
        return false;
    }

    if (settings.participant_count == 0) {
        return playback && recording_from_old_builds(settings);
    }

    const RecordVersion first = records.at(0);
    bool flag = false;
    if (first.build < BUILD_560) {
        flag = keeps_old_rules(first, NAMED_VERSION_33);
    } else {
        const Vote result = vote(records, settings.participant_count, BUILD_560, NAMED_VERSION_33);
        flag = result.keep > result.drop;
    }

    if (!playback) {
        return flag;
    }

    if (settings.local_participant < 0) {
        return false;
    }

    const RecordVersion local = records.at(static_cast<std::size_t>(settings.local_participant));
    if (local.build >= BUILD_560) {
        return flag;
    }

    return keeps_old_rules(local, NAMED_VERSION_33) || local_header_keeps_old_rules(settings);
}

bool select_worm_super(const SettingsBlock& settings, const Records& records, bool playback) {
    if (settings.logic_version >= SELECT_WORM_RULES_UNTIL) {
        return false;
    }

    if (settings.participant_count == 0) {
        return !(playback && settings.build < BUILD_1003);
    }

    const RecordVersion first = records.at(0);
    bool flag = false;
    if (first.build < BUILD_1003) {
        flag = !keeps_old_rules(first, SELECT_WORM_RULES_UNTIL);
    } else {
        // Setbe, so a tie keeps the flag, unlike the 560 vote.
        const Vote result = vote(records, settings.participant_count, BUILD_1003, SELECT_WORM_RULES_UNTIL);
        flag = result.keep <= result.drop;
    }

    if (!playback || settings.local_participant < 0) {
        return flag;
    }

    const RecordVersion local = records.at(static_cast<std::size_t>(settings.local_participant));
    if (local.build >= BUILD_1003) {
        return flag;
    }

    return !keeps_old_rules(local, SELECT_WORM_RULES_UNTIL);
}

}  // namespace

VersionCompatFlags version_compat_flags(const SettingsBlock& settings) {
    const Records records(settings);
    const bool playback = settings.plays_recording != 0;
    VersionCompatFlags flags;
    flags.peers_below_build_560 = peers_below_build_560(settings, records, playback);

    if (playback && flags.peers_below_build_560 && settings.local_participant >= 0) {
        const RecordVersion local = records.at(static_cast<std::size_t>(settings.local_participant));
        flags.local_build_560_to_1130 =
            static_cast<std::uint32_t>(local.build) - static_cast<std::uint32_t>(BUILD_560) < BUILDS_560_TO_1130;
    }

    flags.select_worm_super = select_worm_super(settings, records, playback);
    return flags;
}

}  // namespace wh::sim::setup
