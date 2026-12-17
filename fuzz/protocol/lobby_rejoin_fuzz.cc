// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::protocol::lobby's rejoin (rejoin.h): the input's
// first byte picks the seats' tokens and how the rest is cut into the bytes
// that arrive; the rest comes to a host's door and to a player's call.
// Checks: no crash or sanitizer report; a door takes only a seat of the
// round, and once refused takes nothing more; a call's point is whole only
// as the pieces' whole size says, no more than MOST_POINT_BYTES, and the
// pieces a host makes of it bring a new call to the same point.
#include <wh/protocol/lobby/messages.hh>
#include <wh/protocol/lobby/rejoin.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>
#include <vector>

namespace lobby = wh::protocol::lobby;

namespace {

// A broken invariant ends the run; libFuzzer reports it as a crash.
void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::size_t MOST_CHUNK = 64;

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.empty()) {
        return 0;
    }

    // Rows 1 to 6 seated, their tokens the first byte's.
    lobby::Seats seats{};
    for (std::size_t row = 1; row <= lobby::HOST_SLOTS; ++row) {
        seats.at(row) = static_cast<std::uint32_t>(input.front()) * static_cast<std::uint32_t>(row);
    }

    const std::size_t chunk = (input.front() % MOST_CHUNK) + 1;
    const std::span<const std::uint8_t> bytes = input.subspan(1);
    lobby::RejoinDoor door(seats);
    lobby::RejoinCall call({.row = 1, .token = seats.at(1).value_or(0)});
    require(!call.take_outgoing().empty());

    for (std::size_t at = 0; at < bytes.size(); at += chunk) {
        const std::span<const std::uint8_t> part = bytes.subspan(at, std::min(chunk, bytes.size() - at));
        const lobby::DoorState before = door.state();
        door.received(part);
        door.pass();
        require(before != lobby::DoorState::REFUSED || door.state() == lobby::DoorState::REFUSED);
        static_cast<void>(door.take_outgoing());
        call.received(part);
        static_cast<void>(call.take_outgoing());
    }

    if (door.state() == lobby::DoorState::TAKEN) {
        const auto row = door.row();
        require(row.has_value() && row.value() >= 1 && row.value() <= lobby::HOST_SLOTS);
    }

    if (call.state() == lobby::CallState::POINT) {
        const std::vector<std::uint8_t>& point = call.point();
        require(point.size() <= lobby::MOST_POINT_BYTES);
        lobby::RejoinCall again({.row = 1, .token = 0});
        again.received(lobby::point_pieces(point));
        require(again.state() == lobby::CallState::POINT && again.point() == point);
    }

    call.connection_lost();
    require(call.state() != lobby::CallState::WAITING);
    return 0;
}
