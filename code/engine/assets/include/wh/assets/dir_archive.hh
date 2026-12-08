// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::DirArchive -- WA.exe 3.8.1's .dir archives (Gfx.dir,
// Gfx0.dir, Gfx1.dir, GfxC-*.dir, Water.dir and every theme's Level.dir):
// the table of contents, the name hash, a lookup by name and a record's
// bytes.
//
// Layout, little endian:
//   "DIR\x1A"  u32 file size  u32 offset of the table of contents
//   the records, each at the offset its entry gives (retail archives align
//   them to 4)
//   at the table offset: 4 bytes, then 1024 u32 bucket heads, then the
//   entries; a head or link is the entry's offset from the table offset,
//   0 for none. An entry is u32 next, u32 record offset (from the start of
//   the file), u32 record size, then the NUL-terminated name.
// A name is found in the bucket of its hash, comparing it in lower case
// (A-Z only) against the stored names as they are; every retail name is
// stored in lower case. WA.exe reads the table up to the size the header
// declares, and checks nothing else; the archive is checked whole when it
// is opened here, so a lookup cannot fail on a damaged table.
#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <string_view>
#include <vector>

namespace wh::assets {

inline constexpr std::uint32_t DIR_MAGIC = 0x1A524944;  // "DIR\x1A"
inline constexpr std::size_t DIR_BUCKET_COUNT = 1024;
// The longest name the game looks up in an archive; a longer one stops the
// game with an error.
inline constexpr std::size_t MAX_LOOKUP_NAME = 255;

enum class ArchiveError : std::uint8_t {
    TRUNCATED_HEADER,     // fewer than the 12 header bytes
    BAD_MAGIC,            // not "DIR\x1A"
    TABLE_OUT_OF_FILE,    // the table, up to the declared size, is not inside the file
    TABLE_TOO_SMALL,      // no room for the 1024 bucket heads
    ENTRY_OUT_OF_TABLE,   // a head or link points into the heads or past the table
    UNTERMINATED_NAME,    // an entry's name runs past the table
    ENTRY_REACHED_TWICE,  // a loop, or two chains sharing an entry (WA.exe's in-place fixup corrupts it)
};

enum class LookupError : std::uint8_t {
    NAME_TOO_LONG,  // over max_lookup_name bytes from the current alternative on
    NOT_FOUND,
};

enum class RecordError : std::uint8_t {
    OUTSIDE_FILE,  // the entry's record does not lie inside the file
};

// The name hash: each byte in turn, the 10-bit value is rotated left by one
// and the byte added, modulo 1024.
[[nodiscard]] std::uint16_t dir_name_hash(std::string_view name);

class DirArchive {
public:
    struct Entry {
        std::string_view name;      // into the archive's bytes
        std::uint32_t offset = 0;   // of the record, from the start of the file
        std::uint32_t size = 0;
        std::uint16_t bucket = 0;
    };

    // Takes the whole file and checks its table.
    [[nodiscard]] static std::expected<DirArchive, ArchiveError> open(std::vector<std::uint8_t> file);

    // Entries point into the archive's bytes, so it moves but does not copy.
    DirArchive(const DirArchive&) = delete;
    DirArchive& operator=(const DirArchive&) = delete;
    DirArchive(DirArchive&&) = default;
    DirArchive& operator=(DirArchive&&) = default;
    ~DirArchive() = default;

    // Finds the first of "name|other|..." that the archive has. Each
    // alternative is lower-cased and looked up in turn; within a bucket the
    // first match in link order wins.
    [[nodiscard]] std::expected<Entry, LookupError> find(std::string_view names) const;

    // A record's bytes (the range the game reads for it).
    [[nodiscard]] std::expected<std::span<const std::uint8_t>, RecordError> record(const Entry& entry) const;

    // Every entry, bucket by bucket, each bucket in link order.
    [[nodiscard]] const std::vector<Entry>& entries() const { return entries_; }

    [[nodiscard]] std::uint32_t declared_size() const { return declared_size_; }

    [[nodiscard]] std::uint32_t table_offset() const { return table_offset_; }

private:
    DirArchive() = default;
    [[nodiscard]] std::expected<Entry, LookupError> find_one(std::string_view lower_name) const;

    std::vector<std::uint8_t> file_;
    std::uint32_t declared_size_ = 0;
    std::uint32_t table_offset_ = 0;
    std::vector<Entry> entries_;
    // Per bucket, its entries' positions in entries_ (one past the last).
    std::vector<std::size_t> bucket_ends_;
};

}  // namespace wh::assets
