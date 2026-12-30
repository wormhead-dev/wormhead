// SPDX-License-Identifier: GPL-3.0-or-later
#include <checksum_set.hh>

#include <wh/protocol/commands.hh>

#include <algorithm>
#include <array>
#include <cstdint>

namespace wh::match_engine {

namespace {

namespace commands = protocol::commands;

// Ids in WA.exe's checksum set that commands::Id doesn't name.
constexpr std::array<std::int32_t, 6> UNNAMED_CHECKSUM_SET = {43, 96, 97, 99, 102, 119};

}  // namespace

bool in_checksum_set(commands::Id id) {
    switch (id) {
    case commands::Id::TEAM_CONTROL:
    case commands::Id::SYNC_CHECKSUM:
    case commands::Id::START_CHECKSUM:
    case commands::Id::LOADING_PERCENT:
    case commands::Id::TIMING_REPORT:
    case commands::Id::TEAM_STATUS:
    case commands::Id::CHAT:
    case commands::Id::PATCHED_EXE_REPORT:
    case commands::Id::CHECKSUM_DISAGREED:
    case commands::Id::PLAYER_LEFT:
    case commands::Id::BAD_PACKET:
    case commands::Id::BAD_COMMANDS:
    case commands::Id::BLOB:
    case commands::Id::PACKETS_SKIPPED:
        return true;
    default:
        return std::ranges::contains(UNNAMED_CHECKSUM_SET, static_cast<std::int32_t>(id));
    }
}

}  // namespace wh::match_engine
