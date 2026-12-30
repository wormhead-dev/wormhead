// SPDX-License-Identifier: GPL-3.0-or-later
// A command's id in the match and in a recording's stream. WA.exe's commands
// have one number in both. WORMHEAD's own are numbered past WA.exe's messages
// in the match, where a stream's opcode, a byte, doesn't reach, so they have
// an opcode of their own there, listed in wire_ids.cc.
#pragma once

#include <wh/protocol/commands.hh>
#include <wh/sim/messages/message.hh>

namespace wh::match_engine {

// Whether a stream has an opcode for the command.
[[nodiscard]] bool has_wire_id(sim::MessageId id);

// The opcode of a command that has one.
[[nodiscard]] protocol::commands::Id wire_id(sim::MessageId id);

[[nodiscard]] sim::MessageId message_id(protocol::commands::Id id);

}  // namespace wh::match_engine
