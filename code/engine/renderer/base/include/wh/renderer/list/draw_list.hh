// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::DrawList -- one frame's render records in the order they were
// pushed, with WA.exe's queue budget: at most 2048 records in a 64 KiB pool.
// The push order matters: WA.exe's sort is not stable, so records with equal
// keys come out in an order decided by where they were pushed.
#pragma once

#include <wh/renderer/list/record.hh>

#include <cstdint>
#include <span>
#include <vector>

namespace wh::renderer {

inline constexpr std::size_t MAX_RECORDS = 2048;
inline constexpr std::int32_t POOL_BYTES = 0x10000;

class DrawList {
public:
    // The record pushers: appends the record with the positions its pusher
    // rounds down to whole pixels rounded, and returns true. Refused, with
    // nothing changed, when 2048 records are queued or fewer bytes are left in
    // the pool than the record reserves (record_size). `readable` marks a
    // record that is there to be read (a label, a figure, the crosshair, the
    // arrow or the word over an explosion), not part of the world.
    bool push(const Record& record, bool readable = false);

    // The frame's reset before the objects draw: no records, the whole pool
    // free.
    void clear();

    [[nodiscard]] std::span<const Record> records() const { return records_; }

    // Whether each record is readable, in push order.
    [[nodiscard]] std::span<const std::uint8_t> readable() const { return readable_; }

    [[nodiscard]] std::int32_t free_bytes() const { return free_bytes_; }

private:
    std::vector<Record> records_;
    std::vector<std::uint8_t> readable_;
    std::int32_t free_bytes_ = POOL_BYTES;
};

}  // namespace wh::renderer
