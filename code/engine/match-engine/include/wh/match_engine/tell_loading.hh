// SPDX-License-Identifier: GPL-3.0-or-later
// wh::match_engine::tell_loading -- the network side of a match's loading:
// each percent LoadProgress publishes in an online round, sent to the other
// machines.
#pragma once

#include <cstdint>

namespace wh::protocol::session {
class Session;
}

namespace wh::match_engine {

// What WA.exe does with a published step's `percent` in an online round, on
// the host and on every guest: {10, percent} handed to `session` and drained
// at once, not at the next frame. The peers keep this machine in the round
// while its percents come.
void tell_loading(protocol::session::Session& session, std::int32_t percent);

}  // namespace wh::match_engine
