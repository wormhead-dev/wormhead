// SPDX-License-Identifier: GPL-3.0-or-later
// The request's players and teams into the
// settings block's participants and roster.
#pragma once

#include <wh/sim/setup/match_request.hh>
#include <wh/sim/setup/pre_match.hh>
#include <wh/sim/setup/setup_stop.hh>

#include <array>
#include <cstdint>
#include <expected>
#include <limits>
#include <optional>
#include <span>

namespace wh::sim::setup {

// What the scheme reader reads from a player's version record: a tag
// 0x4096F86B and one byte, or a tag 0x697EE15E and sized, tagged entries.
struct VersionRecord {
    std::int32_t build = -1;                   // Tag 0, or the short form's byte
    std::int32_t version = std::numeric_limits<std::int32_t>::min();  // Tag 3
    std::int32_t message_set = -1;             // Tag 2, below 9
    std::uint32_t flags = 0;                   // Tag 4, xor 0xD25899A7
    std::uint16_t tag_1 = 0;                   // Tag 1
    bool standard_layout = false;              // The first entries are tags 3 and 4, four bytes each
    std::array<std::uint32_t, 2> scheme_id{};  // Tag 5, four or eight bytes

    friend bool operator==(const VersionRecord&, const VersionRecord&) = default;
};

// The scheme reader on the record's bytes up to its first NUL; nothing when
// WA.exe would walk its entries forever (the version record's walk and the check
// after it follow each entry's signed length, and a length that leads back
// to an entry already walked never ends).
[[nodiscard]] std::optional<VersionRecord> parse_version_record(std::span<const std::uint8_t> record);

// The participants, the local player and participant, the alliance count
// and the roster records, with their worms' starting health from the
// scheme. The speech paths it builds lie past the block and are not kept.
// Stops where WA.exe would hang on a version record.
[[nodiscard]] std::expected<void, SetupStop> build_teams_and_scheme(const MatchRequest& request, PreMatch& match);

}  // namespace wh::sim::setup
