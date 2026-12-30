// SPDX-License-Identifier: GPL-3.0-or-later
#include <wire_ids.hh>

namespace wh::match_engine {

protocol::commands::Id wire_id(sim::MessageId id) {
    switch (id) {
    case sim::MessageId::OPEN_ROUND:
        return protocol::commands::Id::OPEN_ROUND;
    case sim::MessageId::TURN_TIME_UP:
        return protocol::commands::Id::TURN_TIME_UP;
    default:
        return static_cast<protocol::commands::Id>(id);
    }
}

sim::MessageId message_id(protocol::commands::Id id) {
    switch (id) {
    case protocol::commands::Id::OPEN_ROUND:
        return sim::MessageId::OPEN_ROUND;
    case protocol::commands::Id::TURN_TIME_UP:
        return sim::MessageId::TURN_TIME_UP;
    default:
        return static_cast<sim::MessageId>(id);
    }
}

}  // namespace wh::match_engine
