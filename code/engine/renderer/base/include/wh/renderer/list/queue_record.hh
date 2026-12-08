// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::read_queue_record -- a record of WA.exe's render queue read
// back from the bytes its pusher wrote into the queue's pool, for a game whose
// own code still fills that queue, and write_queue_record, the bytes a pusher
// writes for a record, for a game whose queue also takes records from a
// renderer of its own: the layouts of the eleven pushers.
//
// A field a pusher writes as a constant, or rounds down to whole pixels, must
// hold what the pusher would have written: anything else means the bytes did
// not come from one of the pushers, and the record is refused. The words some
// pushers never write (type 2's and type 0xE's second depth) are not read.
#pragma once

#include <wh/renderer/list/record.hh>

#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::renderer {

enum class QueueRecordError : std::uint8_t {
    TRUNCATED,      // the bytes end before the record does
    UNKNOWN_TYPE,   // the word at +0 is no type a pusher writes
    NOT_AS_PUSHED,  // a constant or rounded field holds something else
};

// The record at the start of `bytes`, which may run on past it (the pool to
// its end).
[[nodiscard]] std::expected<Record, QueueRecordError> read_queue_record(std::span<const std::uint8_t> bytes);

// The record_size(record) bytes its pusher writes into the pool, the words
// and bytes no pusher writes left 0 (type 2's and type 0xE's +24, type 0xD's
// +21..+23, the polylines' words past their last vertex).
[[nodiscard]] std::vector<std::uint8_t> write_queue_record(const Record& record);

}  // namespace wh::renderer
