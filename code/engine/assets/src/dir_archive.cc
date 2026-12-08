// SPDX-License-Identifier: GPL-3.0-or-later
// The .dir archive: its table of contents, the name hash, a lookup by name
// and a record's range.
#include <wh/assets/dir_archive.hh>

#include <byte_stream.hh>

#include <wh/ids/ascii.hh>

#include <algorithm>
#include <string>

namespace wh::assets {

namespace {

constexpr std::size_t TABLE_LEAD = 4;  // links count from the table offset; the heads start 4 bytes after it
constexpr std::size_t ENTRY_HEADER_SIZE = 12;
constexpr std::uint16_t HASH_MASK = 0x3FF;

}  // namespace

std::uint16_t dir_name_hash(std::string_view name) {
    unsigned hash = 0;

    for (const char character : name) {
        const unsigned rotated = (((hash >> 9) & 1u) | (hash << 1)) & HASH_MASK;
        hash = (rotated + static_cast<unsigned char>(character)) % DIR_BUCKET_COUNT;
    }

    return static_cast<std::uint16_t>(hash);
}

std::expected<DirArchive, ArchiveError> DirArchive::open(std::vector<std::uint8_t> file) {
    ByteStream header(file);
    const auto magic = header.u32();
    const auto declared_size = header.u32();
    const auto table_offset = header.u32();
    if (!magic || !declared_size || !table_offset) {
        return std::unexpected(ArchiveError::TRUNCATED_HEADER);
    }

    if (*magic != DIR_MAGIC) {
        return std::unexpected(ArchiveError::BAD_MAGIC);
    }

    // WA.exe reads declared size - table offset - 4 bytes from table offset + 4.
    const std::uint64_t table_start = std::uint64_t{*table_offset} + TABLE_LEAD;
    if (table_start > *declared_size || *declared_size > file.size()) {
        return std::unexpected(ArchiveError::TABLE_OUT_OF_FILE);
    }

    DirArchive archive;
    archive.file_ = std::move(file);
    archive.declared_size_ = *declared_size;
    archive.table_offset_ = *table_offset;
    const std::uint64_t table_size = *declared_size - table_start;
    const std::span<const std::uint8_t> table =
        std::span(archive.file_).subspan(static_cast<std::size_t>(table_start), static_cast<std::size_t>(table_size));
    const std::size_t heads_size = DIR_BUCKET_COUNT * 4;
    if (table.size() < heads_size) {
        return std::unexpected(ArchiveError::TABLE_TOO_SMALL);
    }

    std::vector<bool> reached(table.size(), false);
    archive.bucket_ends_.reserve(DIR_BUCKET_COUNT);

    for (std::size_t bucket = 0; bucket < DIR_BUCKET_COUNT; ++bucket) {
        std::uint32_t link = u32_at(table, bucket * 4).value();
        while (link != 0) {
            // A link is counted from the table offset, 4 bytes before the heads.
            if (link < TABLE_LEAD + heads_size || link - TABLE_LEAD > table.size() - ENTRY_HEADER_SIZE - 1) {
                return std::unexpected(ArchiveError::ENTRY_OUT_OF_TABLE);
            }

            const std::size_t position = link - TABLE_LEAD;
            if (reached[position]) {
                return std::unexpected(ArchiveError::ENTRY_REACHED_TWICE);
            }

            reached[position] = true;
            const auto name_bytes = table.subspan(position + ENTRY_HEADER_SIZE);
            const auto name_end = std::ranges::find(name_bytes, std::uint8_t{0});
            if (name_end == name_bytes.end()) {
                return std::unexpected(ArchiveError::UNTERMINATED_NAME);
            }

            // NOLINTNEXTLINE(cppcoreguidelines-pro-type-reinterpret-cast): the name is the file's bytes, read as the characters char may alias
            const std::string_view name(reinterpret_cast<const char*>(name_bytes.data()),
                                        static_cast<std::size_t>(name_end - name_bytes.begin()));
            archive.entries_.push_back({.name = name,
                                        .offset = u32_at(table, position + 4).value(),
                                        .size = u32_at(table, position + 8).value(),
                                        .bucket = static_cast<std::uint16_t>(bucket)});
            link = u32_at(table, position).value();
        }

        archive.bucket_ends_.push_back(archive.entries_.size());
    }

    return archive;
}

std::expected<DirArchive::Entry, LookupError> DirArchive::find_one(std::string_view lower_name) const {
    const std::uint16_t bucket = dir_name_hash(lower_name);
    const std::size_t first = bucket == 0 ? 0 : bucket_ends_[bucket - 1u];
    const auto chain = std::span(entries_).subspan(first, bucket_ends_[bucket] - first);
    const auto found = std::ranges::find(chain, lower_name, &Entry::name);
    if (found == chain.end()) {
        return std::unexpected(LookupError::NOT_FOUND);
    }

    return *found;
}

std::expected<DirArchive::Entry, LookupError> DirArchive::find(std::string_view names) const {
    // The name is a C string to WA.exe.
    names = names.substr(0, names.find('\0'));

    for (;;) {
        // strcpy_s copies the rest of the string, alternatives and all.
        if (names.size() > MAX_LOOKUP_NAME) {
            return std::unexpected(LookupError::NAME_TOO_LONG);
        }

        const std::size_t bar = names.find('|');
        const auto found = find_one(ids::ascii_lowered(names.substr(0, bar)));
        if (found || bar == std::string_view::npos) {
            return found;
        }

        names.remove_prefix(bar + 1);
    }
}

std::expected<std::span<const std::uint8_t>, RecordError> DirArchive::record(const Entry& entry) const {
    if (std::uint64_t{entry.offset} + entry.size > file_.size()) {
        return std::unexpected(RecordError::OUTSIDE_FILE);
    }

    return std::span(file_).subspan(entry.offset, entry.size);
}

}  // namespace wh::assets
