// SPDX-License-Identifier: GPL-3.0-or-later
// Builds .dir archives for tests, laid out the way the retail ones are:
// header, records aligned to 4, then the table. Entries go in the bucket of
// their stored name, in the given order.
#pragma once

#include <wh/assets/dir_archive.hh>

#include <support/bytes_builder.hh>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace wh::assets::test {

struct ArchiveRecord {
    std::string name;
    Bytes record;
};

inline Bytes archive_bytes(const std::vector<ArchiveRecord>& stored) {
    constexpr std::size_t BUCKET_COUNT = 1024;
    constexpr std::uint32_t HEADS_SIZE = BUCKET_COUNT * 4;
    constexpr std::uint32_t ENTRY_HEADER_SIZE = 12;
    BytesBuilder file;
    file.u32(DIR_MAGIC).u32(0).u32(0);
    std::vector<std::uint32_t> offsets;

    for (const ArchiveRecord& entry : stored) {
        offsets.push_back(static_cast<std::uint32_t>(file.size()));
        file.bytes(entry.record).align4();
    }

    const auto table = static_cast<std::uint32_t>(file.size());
    // Entry positions in the table, counted from the table offset (heads at 4).
    std::vector<std::uint32_t> links;
    std::uint32_t next_position = 4 + HEADS_SIZE;

    for (const ArchiveRecord& entry : stored) {
        links.push_back(next_position);
        next_position += static_cast<std::uint32_t>(ENTRY_HEADER_SIZE + entry.name.size() + 1);
    }

    std::vector<std::uint32_t> heads(BUCKET_COUNT, 0);
    std::vector<std::uint32_t> nexts(stored.size(), 0);

    for (std::size_t index = stored.size(); index-- > 0;) {
        const std::uint16_t bucket = dir_name_hash(stored[index].name);
        nexts[index] = heads[bucket];
        heads[bucket] = links[index];
    }

    file.u32(0);

    for (const std::uint32_t head : heads) {
        file.u32(head);
    }

    for (std::size_t index = 0; index < stored.size(); ++index) {
        file.u32(nexts[index]).u32(offsets[index]).u32(static_cast<std::uint32_t>(stored[index].record.size()));
        file.text(stored[index].name).u8(0);
    }

    file.patch_u32(4, static_cast<std::uint32_t>(file.size())).patch_u32(8, table);
    return file.take();
}

}  // namespace wh::assets::test
