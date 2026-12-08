// SPDX-License-Identifier: GPL-3.0-or-later
// Test helper: a .dir archive holding the given records under their names
// (the retail layout: header, records aligned to 4, then the table of 1024
// bucket heads and the entries, each in the bucket of its name).
#pragma once

#include <wh/assets/dir_archive.hh>

#include <support/sprite_record.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace wh::renderer::testing {

struct StoredRecord {
    std::string name{};
    std::vector<std::uint8_t> record{};
    // Added to the size the table gives, to make a record run past the file.
    std::uint32_t extra_size = 0;
};

// The archive's bytes, as a file holds them.
inline std::vector<std::uint8_t> test_archive_bytes(const std::vector<StoredRecord>& stored) {
    constexpr std::size_t BUCKET_COUNT = 1024;
    constexpr std::uint32_t HEADS_SIZE = BUCKET_COUNT * 4;
    constexpr std::uint32_t ENTRY_HEADER_SIZE = 12;
    RecordBytes file;
    file.u32(assets::DIR_MAGIC);
    file.u32(0);
    file.u32(0);
    std::vector<std::uint32_t> offsets;

    for (const StoredRecord& entry : stored) {
        offsets.push_back(static_cast<std::uint32_t>(file.size()));

        for (const std::uint8_t byte : entry.record) {
            file.u8(byte);
        }

        file.align4();
    }

    const auto table = static_cast<std::uint32_t>(file.size());
    std::vector<std::uint32_t> links;
    std::uint32_t next_position = 4 + HEADS_SIZE;

    for (const StoredRecord& entry : stored) {
        links.push_back(next_position);
        next_position += static_cast<std::uint32_t>(ENTRY_HEADER_SIZE + entry.name.size() + 1);
    }

    std::vector<std::uint32_t> heads(BUCKET_COUNT, 0);
    std::vector<std::uint32_t> nexts(stored.size(), 0);

    for (std::size_t index = stored.size(); index-- > 0;) {
        const std::uint16_t bucket = assets::dir_name_hash(stored[index].name);
        nexts[index] = heads[bucket];
        heads[bucket] = links[index];
    }

    file.u32(0);

    for (const std::uint32_t head : heads) {
        file.u32(head);
    }

    for (std::size_t index = 0; index < stored.size(); ++index) {
        file.u32(nexts[index]);
        file.u32(offsets[index]);
        file.u32(static_cast<std::uint32_t>(stored[index].record.size()) + stored[index].extra_size);

        for (const char letter : stored[index].name) {
            file.u8(static_cast<std::uint8_t>(letter));
        }

        file.u8(0);
    }

    file.patch_u32(4, static_cast<std::uint32_t>(file.size()));
    file.patch_u32(8, table);
    return file.take();
}

inline assets::DirArchive test_archive(const std::vector<StoredRecord>& stored) {
    auto archive = assets::DirArchive::open(test_archive_bytes(stored));
    REQUIRE(archive.has_value());
    return std::move(*archive);
}

}  // namespace wh::renderer::testing
