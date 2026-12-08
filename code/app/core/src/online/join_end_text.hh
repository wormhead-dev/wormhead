// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <wh/protocol/lobby/client.hh>

#include <string>

namespace wh::app {

// Why a join of a game ended, as the lobby page and the toast tell it:
// none for the player's own leaving.
[[nodiscard]] std::string join_end_text(protocol::lobby::End end);

}  // namespace wh::app
