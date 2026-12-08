// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer's render records as text, one line each, for diffing the
// queue WA.exe built for a frame (read back with read_queue_record) against
// the draw list a frontend built for the same frame: the record's place in
// the queue, WA.exe's type number and its sort key, then its fields as
// name=value pairs, 16.16 values, sprites and keys in hex. A picture's
// number differs between the game and the frontend,
// so a diff should not compare `image`.
#pragma once

#include <wh/renderer/list/record.hh>

#include <cstdint>
#include <span>
#include <string>

namespace wh::renderer {

// One record's line, without its index or the line's end.
[[nodiscard]] std::string record_text(const Record& record);

// Every record, in order: `index<TAB>line` and a newline each.
[[nodiscard]] std::string records_text(std::span<const Record> records);

// A frame's records hashed apart by what they draw (record_part), so two
// frames' worlds compare whatever is drawn over them: a LaneHash of each
// record in the order they were pushed, its type, its key and then the
// fields its line shows, in that order, one word each (a polyline's count of
// corners before them, a tiled background's anchoring as 0 or 1), without its
// pictures' numbers, which differ between the game and the frontend (as a diff of the two sides reads them, `image=*`).
struct QueueHashes {
    std::uint64_t world = 0;
    std::uint64_t ui = 0;

    friend bool operator==(const QueueHashes&, const QueueHashes&) = default;
};

[[nodiscard]] QueueHashes queue_hashes(std::span<const Record> records);

}  // namespace wh::renderer
