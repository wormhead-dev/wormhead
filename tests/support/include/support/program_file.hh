// SPDX-License-Identifier: GPL-3.0-or-later
// A made-up Windows program holding resources of one type, or of several,
// for the tests of what reads WA.exe's own pictures, schemes and version: the DOS stub's pointer, the
// PE headers, one section, and in it the resource tree (the resources, by
// id, in one language each) and their bytes. Where each part lands is fixed, so a test can spoil
// one in place.
#pragma once

#include <support/bytes_builder.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>
#include <vector>

namespace wh::assets::test {

inline constexpr std::uint32_t PROGRAM_PE_AT = 0x40;
inline constexpr std::uint32_t PROGRAM_OPTIONAL_AT = PROGRAM_PE_AT + 24;
inline constexpr std::uint16_t PROGRAM_PE32 = 0x10B;
inline constexpr std::uint16_t PROGRAM_PE32_PLUS = 0x20B;
inline constexpr std::uint32_t PROGRAM_SECTION_ADDRESS = 0x1000;
// The section's bytes in the file: the resource tree's root directory first.
inline constexpr std::uint32_t PROGRAM_SECTION_OFFSET = 0x200;
inline constexpr std::uint32_t PROGRAM_TYPE_DIRECTORY = 0x20;
inline constexpr std::uint32_t PROGRAM_SUBDIRECTORY = 0x80000000U;
inline constexpr std::uint32_t PROGRAM_LANGUAGE = 0x409;
inline constexpr std::uint32_t PROGRAM_BITMAP_TYPE = 2;

struct ProgramBitmap {
    std::uint32_t id = 0;
    std::vector<std::uint8_t> bytes;
};

struct ProgramMade {
    std::uint16_t format = PROGRAM_PE32;
    // A string-named entry ahead of the ids in the bitmaps' directory, as
    // programs with named resources have.
    bool named_entry = false;
    // The resources' type: bitmaps, or another, such as a version's.
    std::uint32_t type = PROGRAM_BITMAP_TYPE;
    // A type known by its name instead, such as "SCHEMES", when not empty:
    // the name's string follows the resources' bytes.
    std::string_view type_name{};
};

// Where the resource tree's parts land, relative to its root, for
// `bitmaps` bitmaps.
struct ProgramLayout {
    std::uint32_t bitmaps = 1;
    bool named_entry = false;

    [[nodiscard]] std::uint32_t entries() const { return bitmaps + (named_entry ? 1U : 0U); }

    [[nodiscard]] std::uint32_t name_directory(std::uint32_t index) const {
        return PROGRAM_TYPE_DIRECTORY + 16 + (8 * entries()) + (24 * index);
    }

    [[nodiscard]] std::uint32_t data_entry(std::uint32_t index) const { return name_directory(bitmaps) + (16 * index); }

    [[nodiscard]] std::uint32_t data(std::uint32_t index, std::span<const ProgramBitmap> all) const {
        std::uint32_t at = data_entry(bitmaps);
        for (std::uint32_t before = 0; before < index; ++before) {
            at += (static_cast<std::uint32_t>(all[before].bytes.size()) + 3U) & ~3U;
        }

        return at;
    }
};

inline void put_u16(Bytes& bytes, std::size_t at, std::uint32_t value) {
    if (bytes.size() < at + 2) {
        bytes.resize(at + 2);
    }

    bytes[at] = static_cast<std::uint8_t>(value & 0xFFU);
    bytes[at + 1] = static_cast<std::uint8_t>((value >> 8) & 0xFFU);
}

inline void put_u32(Bytes& bytes, std::size_t at, std::uint32_t value) {
    put_u16(bytes, at, value & 0xFFFFU);
    put_u16(bytes, at + 2, value >> 16);
}

// The optional header's size and its count of data directories' place.
inline std::uint32_t program_optional_size(std::uint16_t format) { return format == PROGRAM_PE32 ? 224U : 240U; }

inline std::uint32_t program_directory_count_at(std::uint16_t format) {
    return PROGRAM_OPTIONAL_AT + (format == PROGRAM_PE32 ? 92U : 108U);
}

// The DOS stub's pointer, the PE headers and the one section, whose bytes,
// `tree_size` of them, hold the resource tree: zeroes, to fill in.
inline Bytes program_headers(std::uint16_t format, std::uint32_t tree_size) {
    Bytes bytes(PROGRAM_PE_AT, 0);
    bytes[0] = 'M';
    bytes[1] = 'Z';
    put_u32(bytes, 0x3C, PROGRAM_PE_AT);
    put_u32(bytes, PROGRAM_PE_AT, 0x00004550);
    put_u16(bytes, PROGRAM_PE_AT + 4 + 2, 1);
    const std::uint32_t optional_size = program_optional_size(format);
    put_u16(bytes, PROGRAM_PE_AT + 4 + 16, optional_size);
    put_u16(bytes, PROGRAM_OPTIONAL_AT, format);
    const std::uint32_t count_at = program_directory_count_at(format);
    put_u32(bytes, count_at, 16);
    put_u32(bytes, count_at + 4 + 16, PROGRAM_SECTION_ADDRESS);
    put_u32(bytes, count_at + 4 + 20, tree_size);
    const std::uint32_t section = PROGRAM_OPTIONAL_AT + optional_size;
    put_u32(bytes, section + 8, tree_size);
    put_u32(bytes, section + 12, PROGRAM_SECTION_ADDRESS);
    put_u32(bytes, section + 16, tree_size);
    put_u32(bytes, section + 20, PROGRAM_SECTION_OFFSET);
    bytes.resize(PROGRAM_SECTION_OFFSET + tree_size, 0);
    return bytes;
}

inline Bytes program_file(std::span<const ProgramBitmap> bitmaps, const ProgramMade& made = {}) {
    const ProgramLayout layout{.bitmaps = static_cast<std::uint32_t>(bitmaps.size()), .named_entry = made.named_entry};
    const std::uint32_t type_name_at = layout.data(layout.bitmaps, bitmaps);
    const auto type_name_size = static_cast<std::uint32_t>(2 + (2 * made.type_name.size()));
    const std::uint32_t tree_size = type_name_at + (made.type_name.empty() ? 0U : (type_name_size + 3U) & ~3U);
    Bytes bytes = program_headers(made.format, tree_size);

    const std::uint32_t root = PROGRAM_SECTION_OFFSET;
    if (made.type_name.empty()) {
        put_u16(bytes, root + 14, 1);
        put_u32(bytes, root + 16, made.type);
    } else {
        put_u16(bytes, root + 12, 1);
        put_u32(bytes, root + 16, PROGRAM_SUBDIRECTORY | type_name_at);
        put_u16(bytes, root + type_name_at, static_cast<std::uint32_t>(made.type_name.size()));
        for (std::size_t index = 0; index < made.type_name.size(); ++index) {
            put_u16(bytes, root + type_name_at + 2 + (2 * index), static_cast<std::uint8_t>(made.type_name[index]));
        }
    }

    put_u32(bytes, root + 20, PROGRAM_SUBDIRECTORY | PROGRAM_TYPE_DIRECTORY);
    const std::uint32_t types = root + PROGRAM_TYPE_DIRECTORY;
    put_u16(bytes, types + 12, made.named_entry ? 1 : 0);
    put_u16(bytes, types + 14, layout.bitmaps);
    std::uint32_t entry = types + 16;
    if (made.named_entry) {
        put_u32(bytes, entry, PROGRAM_SUBDIRECTORY);
        put_u32(bytes, entry + 4, PROGRAM_SUBDIRECTORY | layout.name_directory(0));
        entry += 8;
    }

    for (std::uint32_t index = 0; index < layout.bitmaps; ++index) {
        put_u32(bytes, entry + (8 * index), bitmaps[index].id);
        put_u32(bytes, entry + (8 * index) + 4, PROGRAM_SUBDIRECTORY | layout.name_directory(index));
        const std::uint32_t names = root + layout.name_directory(index);
        put_u16(bytes, names + 14, 1);
        put_u32(bytes, names + 16, PROGRAM_LANGUAGE);
        put_u32(bytes, names + 20, layout.data_entry(index));
        const std::uint32_t data = layout.data(index, bitmaps);
        put_u32(bytes, root + layout.data_entry(index), PROGRAM_SECTION_ADDRESS + data);
        put_u32(bytes, root + layout.data_entry(index) + 4, static_cast<std::uint32_t>(bitmaps[index].bytes.size()));
        std::ranges::copy(bitmaps[index].bytes,
                          bytes.begin() + static_cast<std::ptrdiff_t>(root) + static_cast<std::ptrdiff_t>(data));
    }

    return bytes;
}

// One type of a made-up program's resources: known by its id, or by its
// name when that isn't empty.
struct ProgramResources {
    std::uint32_t type = PROGRAM_BITMAP_TYPE;
    std::string_view type_name{};
    std::vector<ProgramBitmap> resources;
};

// A made-up program holding resources of several types, as WA.exe does:
// the named types first, then the others, and each type's resources,
// smallest id first.
inline Bytes program_of_types(std::span<const ProgramResources> given) {
    std::vector<ProgramResources> types(given.begin(), given.end());
    for (ProgramResources& type : types) {
        std::ranges::sort(type.resources, {}, &ProgramBitmap::id);
    }

    std::ranges::stable_sort(types, [](const ProgramResources& left, const ProgramResources& right) {
        if (left.type_name.empty() != right.type_name.empty()) {
            return !left.type_name.empty();
        }

        return left.type_name.empty() && left.type < right.type;
    });

    constexpr std::uint32_t DIRECTORY = 16;
    constexpr std::uint32_t ENTRY = 8;
    constexpr std::uint32_t DATA_ENTRY = 16;
    const auto aligned = [](std::size_t size) { return (static_cast<std::uint32_t>(size) + 3U) & ~3U; };

    // Where each part lands, relative to the tree's root.
    std::uint32_t at = DIRECTORY + (ENTRY * static_cast<std::uint32_t>(types.size()));
    std::vector<std::uint32_t> type_directories;
    std::uint32_t resources = 0;
    for (const ProgramResources& type : types) {
        type_directories.push_back(at);
        at += DIRECTORY + (ENTRY * static_cast<std::uint32_t>(type.resources.size()));
        resources += static_cast<std::uint32_t>(type.resources.size());
    }

    const std::uint32_t id_directories = at;
    const std::uint32_t data_entries = id_directories + ((DIRECTORY + ENTRY) * resources);
    at = data_entries + (DATA_ENTRY * resources);
    std::vector<std::uint32_t> names;
    for (const ProgramResources& type : types) {
        names.push_back(at);
        at += type.type_name.empty() ? 0U : aligned(2 + (2 * type.type_name.size()));
    }

    std::vector<std::uint32_t> data;
    for (const ProgramResources& type : types) {
        for (const ProgramBitmap& resource : type.resources) {
            data.push_back(at);
            at += aligned(resource.bytes.size());
        }
    }

    Bytes bytes = program_headers(PROGRAM_PE32, at);
    const std::uint32_t root = PROGRAM_SECTION_OFFSET;
    const auto named = static_cast<std::uint32_t>(
        std::ranges::count_if(types, [](const ProgramResources& type) { return !type.type_name.empty(); }));
    put_u16(bytes, root + 12, named);
    put_u16(bytes, root + 14, static_cast<std::uint32_t>(types.size()) - named);
    std::uint32_t resource = 0;
    for (std::size_t index = 0; index < types.size(); ++index) {
        const ProgramResources& type = types[index];
        const std::uint32_t entry = root + DIRECTORY + (ENTRY * static_cast<std::uint32_t>(index));
        if (type.type_name.empty()) {
            put_u32(bytes, entry, type.type);
        } else {
            put_u32(bytes, entry, PROGRAM_SUBDIRECTORY | names[index]);
            put_u16(bytes, root + names[index], static_cast<std::uint32_t>(type.type_name.size()));
            for (std::size_t letter = 0; letter < type.type_name.size(); ++letter) {
                put_u16(bytes, root + names[index] + 2 + (2 * letter),
                        static_cast<std::uint8_t>(type.type_name[letter]));
            }
        }

        put_u32(bytes, entry + 4, PROGRAM_SUBDIRECTORY | type_directories[index]);
        const std::uint32_t directory = root + type_directories[index];
        put_u16(bytes, directory + 14, static_cast<std::uint32_t>(type.resources.size()));
        for (std::size_t place = 0; place < type.resources.size(); ++place, ++resource) {
            const ProgramBitmap& made = type.resources[place];
            const std::uint32_t ids = id_directories + ((DIRECTORY + ENTRY) * resource);
            const std::uint32_t data_entry = data_entries + (DATA_ENTRY * resource);
            put_u32(bytes, directory + DIRECTORY + (ENTRY * static_cast<std::uint32_t>(place)), made.id);
            put_u32(bytes, directory + DIRECTORY + (ENTRY * static_cast<std::uint32_t>(place)) + 4,
                    PROGRAM_SUBDIRECTORY | ids);
            put_u16(bytes, root + ids + 14, 1);
            put_u32(bytes, root + ids + DIRECTORY, PROGRAM_LANGUAGE);
            put_u32(bytes, root + ids + DIRECTORY + 4, data_entry);
            put_u32(bytes, root + data_entry, PROGRAM_SECTION_ADDRESS + data[resource]);
            put_u32(bytes, root + data_entry + 4, static_cast<std::uint32_t>(made.bytes.size()));
            std::ranges::copy(made.bytes, bytes.begin() + static_cast<std::ptrdiff_t>(root) +
                                              static_cast<std::ptrdiff_t>(data[resource]));
        }
    }

    return bytes;
}

inline constexpr std::uint32_t PROGRAM_VERSION_TYPE = 16;
inline constexpr std::uint32_t PROGRAM_VERSION_ID = 1;
// A VS_VERSION_INFO block's parts: its key's place and the fixed file info's.
inline constexpr std::string_view PROGRAM_VERSION_KEY = "VS_VERSION_INFO";
inline constexpr std::size_t PROGRAM_VERSION_KEY_AT = 6;
inline constexpr std::size_t PROGRAM_FIXED_INFO_AT = 40;
inline constexpr std::uint32_t PROGRAM_FIXED_INFO_SIZE = 52;
inline constexpr std::uint32_t PROGRAM_FIXED_INFO_SIGNATURE = 0xFEEF04BDU;

// A VS_VERSION_INFO block with its fixed file info and no children: the
// file version's high and low words, and a product version unlike it.
inline Bytes program_version_info(std::uint32_t file_high, std::uint32_t file_low) {
    constexpr std::uint32_t PRODUCT_VERSION = 0x00090009U;
    Bytes info;
    put_u16(info, 0, PROGRAM_FIXED_INFO_AT + PROGRAM_FIXED_INFO_SIZE);
    put_u16(info, 2, PROGRAM_FIXED_INFO_SIZE);
    put_u16(info, 4, 0);
    for (std::size_t index = 0; index < PROGRAM_VERSION_KEY.size(); ++index) {
        put_u16(info, PROGRAM_VERSION_KEY_AT + (index * 2), static_cast<std::uint8_t>(PROGRAM_VERSION_KEY[index]));
    }

    put_u16(info, PROGRAM_VERSION_KEY_AT + (PROGRAM_VERSION_KEY.size() * 2), 0);
    put_u32(info, PROGRAM_FIXED_INFO_AT, PROGRAM_FIXED_INFO_SIGNATURE);
    put_u32(info, PROGRAM_FIXED_INFO_AT + 4, 0x00010000U);
    put_u32(info, PROGRAM_FIXED_INFO_AT + 8, file_high);
    put_u32(info, PROGRAM_FIXED_INFO_AT + 12, file_low);
    put_u32(info, PROGRAM_FIXED_INFO_AT + 16, PRODUCT_VERSION);
    put_u32(info, PROGRAM_FIXED_INFO_AT + 20, PRODUCT_VERSION);
    info.resize(PROGRAM_FIXED_INFO_AT + PROGRAM_FIXED_INFO_SIZE, 0);
    return info;
}

// A program whose only resource is `info`, as its version resource.
inline Bytes program_with_version(const Bytes& info, std::uint32_t id = PROGRAM_VERSION_ID) {
    const std::vector<ProgramBitmap> resources{{.id = id, .bytes = info}};
    return program_file(resources, {.type = PROGRAM_VERSION_TYPE});
}

}  // namespace wh::assets::test
