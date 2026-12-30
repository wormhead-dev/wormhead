// SPDX-License-Identifier: GPL-3.0-or-later
// The commands WA.exe takes while a checksum is due (its checksum set):
// checksums, reports, chat, a player's leaving and a team's surrender. Any
// other command that comes first means the checksum is missing, in a replay
// (ReplayChecks) and in another player's turn online (Engine::takes_peer_command).
#pragma once

#include <wh/protocol/commands.hh>

namespace wh::match_engine {

[[nodiscard]] bool in_checksum_set(protocol::commands::Id id);

}  // namespace wh::match_engine
