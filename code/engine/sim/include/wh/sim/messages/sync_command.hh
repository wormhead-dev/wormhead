// SPDX-License-Identifier: GPL-3.0-or-later
// The engine's commands that keep the machines of a network in step: 8 is a
// sync point's frame and checksum, 9 a peer's checksum at the start, 10 the
// time it gives itself to start, and 12 the host's timing report, which may
// carry a player's quit. The manager passes them on untaken.
#pragma once

#include <wh/sim/messages/message.hh>
#include <wh/sim/messages/payload.hh>

#include <cstddef>
#include <cstdint>

namespace wh::sim {

struct SyncChecksum {
    static constexpr MessageId ID = MessageId::SYNC_CHECKSUM;
    std::uint32_t frame = 0;     // [0]
    std::uint32_t checksum = 0;  // [1]
    friend bool operator==(const SyncChecksum&, const SyncChecksum&) = default;
};

struct StartChecksum {
    static constexpr MessageId ID = MessageId::START_CHECKSUM;
    std::uint32_t checksum = 0;  // [0]
    friend bool operator==(const StartChecksum&, const StartChecksum&) = default;
};

struct LoadingPercent {
    static constexpr MessageId ID = MessageId::LOADING_PERCENT;
    std::int32_t percent = 0;  // [0]: a single byte on the wire
    friend bool operator==(const LoadingPercent&, const LoadingPercent&) = default;
};

struct TimingReport {
    static constexpr MessageId ID = MessageId::TIMING_REPORT;
    // [0]: the frames it was late, or for a quit the player in its high byte
    // and the 24 bits command 119 keeps.
    std::int32_t timing = 0;
    std::int32_t size = 0;  // [1]: 32 for a quit
    friend bool operator==(const TimingReport&, const TimingReport&) = default;
};

static_assert(sizeof(SyncChecksum) == 8 && offsetof(SyncChecksum, checksum) == 4);
static_assert(WordLayout<SyncChecksum> && MessageType<SyncChecksum>);
static_assert(sizeof(StartChecksum) == 4 && WordLayout<StartChecksum> && MessageType<StartChecksum>);
static_assert(sizeof(LoadingPercent) == 4 && WordLayout<LoadingPercent> && MessageType<LoadingPercent>);
static_assert(sizeof(TimingReport) == 8 && offsetof(TimingReport, size) == 4);
static_assert(WordLayout<TimingReport> && MessageType<TimingReport>);

}  // namespace wh::sim
