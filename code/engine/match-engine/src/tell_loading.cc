// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/match_engine/tell_loading.hh>

#include <wh/match_engine/recording.hh>
#include <wh/protocol/commands.hh>
#include <wh/protocol/session/session.hh>
#include <wh/sim/command.hh>
#include <wh/sim/messages/message.hh>

#include <cstdint>
#include <deque>

namespace wh::match_engine {

namespace {

// Command 10's payload: one word, of which the wire carries a byte.
constexpr std::int32_t PERCENT_BYTES = 4;

}  // namespace

void tell_loading(protocol::session::Session& session, std::int32_t percent) {
    std::deque<protocol::commands::Command> queue{
        wire_command({.id = sim::MessageId::LOADING_PERCENT, .payload = {percent}, .size = PERCENT_BYTES})};
    // A queue with no room for it drops it, where WA.exe would crash.
    static_cast<void>(session.flush(queue));
    session.drain_now();
}

}  // namespace wh::match_engine
