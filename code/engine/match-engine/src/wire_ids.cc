// SPDX-License-Identifier: GPL-3.0-or-later
#include <wire_ids.hh>

#include <algorithm>
#include <array>
#include <cassert>
#include <cstdint>
#include <limits>
#include <utility>

namespace wh::match_engine {

namespace {

struct OwnCommand {
    sim::MessageId id;
    protocol::commands::Id opcode;
};

// WORMHEAD's own commands.
constexpr std::array OWN_COMMANDS{
    OwnCommand{.id = sim::MessageId::OPEN_ROUND, .opcode = protocol::commands::Id::OPEN_ROUND},
    OwnCommand{.id = sim::MessageId::TURN_TIME_UP, .opcode = protocol::commands::Id::TURN_TIME_UP},
};

}  // namespace

bool has_wire_id(sim::MessageId id) {
    return std::to_underlying(id) <= std::numeric_limits<std::uint8_t>::max() ||
           std::ranges::contains(OWN_COMMANDS, id, &OwnCommand::id);
}

protocol::commands::Id wire_id(sim::MessageId id) {
    assert(has_wire_id(id));
    const auto own = std::ranges::find(OWN_COMMANDS, id, &OwnCommand::id);
    return own != OWN_COMMANDS.end() ? own->opcode : static_cast<protocol::commands::Id>(id);
}

sim::MessageId message_id(protocol::commands::Id id) {
    const auto own = std::ranges::find(OWN_COMMANDS, id, &OwnCommand::opcode);
    return own != OWN_COMMANDS.end() ? own->id : static_cast<sim::MessageId>(id);
}

}  // namespace wh::match_engine
