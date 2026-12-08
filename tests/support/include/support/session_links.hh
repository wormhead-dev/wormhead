// SPDX-License-Identifier: GPL-3.0-or-later
// Connections for the session tests: a scripted link whose messages and
// state a test sets, and a wire joining a host's link to a client's.
#pragma once

#include <wh/protocol/framing.hh>
#include <wh/protocol/session/session.hh>

#include <cstddef>
#include <cstdint>
#include <deque>
#include <expected>
#include <memory>
#include <span>
#include <vector>

namespace wh::protocol::test {

using Message = std::vector<std::uint8_t>;

// What a link would read next, or the socket error its receive fails with.
using Arrival = std::expected<Message, std::int32_t>;

class ScriptedLink final : public session::Link {
public:
    [[nodiscard]] bool connected() const override { return state == 3; }

    [[nodiscard]] bool connecting() const override { return state == 2; }

    [[nodiscard]] std::int32_t send_backlog() const override { return backlog; }

    std::expected<Message, std::int32_t> receive(std::size_t capacity) override {
        capacities.push_back(capacity);

        if (inbox.empty()) {
            return std::unexpected(idle_error);
        }

        Arrival next = std::move(inbox.front());
        inbox.pop_front();
        return next;
    }

    std::expected<void, std::int32_t> send(std::span<const std::uint8_t> body) override {
        sent.emplace_back(body.begin(), body.end());

        if (send_error != 0) {
            return std::unexpected(send_error);
        }

        if (peer != nullptr) {
            peer->inbox.emplace_back(Message(body.begin(), body.end()));
        }

        return {};
    }

    std::int32_t close(wh::protocol::session::LeaveReason reason) override {
        closed_with.push_back(reason);
        state = 0;
        return close_error;
    }

    void set_channel(framing::Channel to) override { channel = to; }

    std::int32_t state = 3;
    std::int32_t backlog = 0;
    std::int32_t idle_error = 10035;
    std::int32_t send_error = 0;
    std::int32_t close_error = 0;
    framing::Channel channel = framing::Channel::LOBBY;
    std::deque<Arrival> inbox;
    std::vector<Message> sent;
    std::vector<std::size_t> capacities;
    std::vector<wh::protocol::session::LeaveReason> closed_with;
    // What this link sends arrives on `peer`.
    ScriptedLink* peer = nullptr;
};

// Two links whose sends arrive at each other, as a TCP connection's ends.
struct Wire {
    Wire() {
        host_end.peer = &client_end;
        client_end.peer = &host_end;
    }

    Wire(const Wire&) = delete;
    Wire& operator=(const Wire&) = delete;
    Wire(Wire&&) = delete;
    Wire& operator=(Wire&&) = delete;
    ~Wire() = default;

    ScriptedLink host_end;
    ScriptedLink client_end;
};

}  // namespace wh::protocol::test
