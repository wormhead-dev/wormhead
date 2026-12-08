// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/program/program_resource.hh>

#include <byte_stream.hh>

#include <wh/ids/ascii.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace wh::assets {

namespace {

constexpr std::uint16_t DOS_MAGIC = 0x5A4D;      // "MZ"
constexpr std::uint32_t PE_MAGIC = 0x00004550;   // "PE\0\0"
constexpr std::size_t PE_POINTER_AT = 0x3C;      // e_lfanew
constexpr std::size_t FILE_HEADER_SIZE = 20;     // the COFF header after the magic
constexpr std::size_t SECTION_COUNT_AT = 2;      // into the COFF header
constexpr std::size_t OPTIONAL_SIZE_AT = 16;     // into the COFF header
constexpr std::uint16_t PE32 = 0x10B;
constexpr std::uint16_t PE32_PLUS = 0x20B;
// Into the optional header: the number of data directories, then the
// directories, eight bytes each.
constexpr std::size_t PE32_DIRECTORY_COUNT_AT = 92;
constexpr std::size_t PE32_PLUS_DIRECTORY_COUNT_AT = 108;
constexpr std::size_t DIRECTORY_SIZE = 8;
constexpr std::uint32_t RESOURCE_DIRECTORY = 2;
constexpr std::size_t SECTION_HEADER_SIZE = 40;
// Into a section's header: its address, then its size and offset in the file.
constexpr std::size_t SECTION_ADDRESS_AT = 12;
// A resource directory's header, then its entries: names first, then ids.
constexpr std::size_t TREE_NAMED_COUNT_AT = 12;
constexpr std::size_t TREE_HEADER_SIZE = 16;
constexpr std::size_t TREE_ENTRY_SIZE = 8;
constexpr std::uint32_t SUBDIRECTORY = 0x80000000U;
// A directory entry whose name is a string: the string's offset in the tree.
constexpr std::uint32_t NAMED = 0x80000000U;
constexpr std::uint16_t ASCII_LAST = 0x7F;

// A resource type or id: a number, or a name when `name` is not empty.
struct Key {
    std::uint32_t id = 0;
    std::string_view name{};
};

struct Section {
    std::uint32_t virtual_address = 0;
    std::uint32_t raw_size = 0;
    std::uint32_t raw_offset = 0;
};

// Where the bytes at `rva`, `size` long, sit in the file: in a section's
// raw data, never past it.
std::optional<std::size_t> file_offset(std::span<const Section> sections, std::uint64_t rva, std::uint64_t size,
                                       std::size_t file_size) {
    for (const Section& section : sections) {
        const std::uint64_t start = section.virtual_address;
        if (rva < start || rva - start + size > section.raw_size) {
            continue;
        }

        const std::uint64_t at = section.raw_offset + (rva - start);
        if (at + size > file_size) {
            return std::nullopt;
        }

        return static_cast<std::size_t>(at);
    }

    return std::nullopt;
}

// Whether the string at `at` in the resource tree (a count of UTF-16 units,
// then the units) is `name`, ASCII letters folded as Windows folds them.
std::expected<bool, ProgramError> name_is(std::span<const std::uint8_t> tree, std::uint32_t at, std::string_view name) {
    const auto length = u16_at(tree, at);
    if (!length) {
        return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
    }

    if (*length != name.size()) {
        return false;
    }

    for (std::size_t index = 0; index < name.size(); ++index) {
        const auto unit = u16_at(tree, std::size_t{at} + 2 + (index * 2));
        if (!unit) {
            return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
        }

        if (*unit > ASCII_LAST || ids::ascii_lower(static_cast<char>(*unit)) != ids::ascii_lower(name[index])) {
            return false;
        }
    }

    return true;
}

// The entry of directory `at` in the resource tree `tree` that `key` names,
// or its first id entry when `key` is none: the offset it holds.
std::expected<std::uint32_t, ProgramError> tree_entry(std::span<const std::uint8_t> tree, std::uint32_t at,
                                                      std::optional<Key> key, ProgramError missing) {
    const auto named = u16_at(tree, at + TREE_NAMED_COUNT_AT);
    const auto ids = u16_at(tree, at + TREE_NAMED_COUNT_AT + 2);
    if (!named || !ids) {
        return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
    }

    // Named entries come first, then the ids.
    const bool by_name = key.has_value() && !key->name.empty();
    const std::size_t first =
        std::size_t{at} + TREE_HEADER_SIZE + (by_name ? 0 : std::size_t{*named} * TREE_ENTRY_SIZE);
    const std::size_t count = by_name ? *named : *ids;
    for (std::size_t entry = 0; entry < count; ++entry) {
        const std::size_t place = first + (entry * TREE_ENTRY_SIZE);
        const auto name = u32_at(tree, place);
        const auto offset = u32_at(tree, place + 4);
        if (!name || !offset) {
            return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
        }

        if (!key) {
            return *offset;
        }

        if (!by_name) {
            if (*name == key->id) {
                return *offset;
            }

            continue;
        }

        if ((*name & NAMED) == 0) {
            return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
        }

        const auto same = name_is(tree, *name & ~NAMED, key->name);
        if (!same) {
            return std::unexpected(same.error());
        }

        if (*same) {
            return *offset;
        }
    }

    return std::unexpected(missing);
}

// The offset a directory entry holds, which must be a subdirectory's.
std::expected<std::uint32_t, ProgramError> subdirectory(std::uint32_t offset) {
    if ((offset & SUBDIRECTORY) == 0) {
        return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
    }

    return offset & ~SUBDIRECTORY;
}

std::expected<std::span<const std::uint8_t>, ProgramError> find_resource(std::span<const std::uint8_t> program,
                                                                         Key type, std::uint32_t id) {
    if (u16_at(program, 0) != DOS_MAGIC) {
        return std::unexpected(ProgramError::NOT_PROGRAM);
    }

    const auto pe_at = u32_at(program, PE_POINTER_AT);
    if (!pe_at) {
        return std::unexpected(ProgramError::TRUNCATED_HEADER);
    }

    if (u32_at(program, *pe_at) != PE_MAGIC) {
        return std::unexpected(ProgramError::NOT_PROGRAM);
    }

    const std::size_t file_header = std::size_t{*pe_at} + 4;
    const auto section_count = u16_at(program, file_header + SECTION_COUNT_AT);
    const auto optional_size = u16_at(program, file_header + OPTIONAL_SIZE_AT);
    const std::size_t optional_header = file_header + FILE_HEADER_SIZE;
    const auto format = u16_at(program, optional_header);
    if (!section_count || !optional_size || !format) {
        return std::unexpected(ProgramError::TRUNCATED_HEADER);
    }

    if (*format != PE32 && *format != PE32_PLUS) {
        return std::unexpected(ProgramError::UNSUPPORTED_FORMAT);
    }

    const std::size_t count_at = *format == PE32 ? PE32_DIRECTORY_COUNT_AT : PE32_PLUS_DIRECTORY_COUNT_AT;
    const auto directories = u32_at(program, optional_header + count_at);
    if (!directories) {
        return std::unexpected(ProgramError::TRUNCATED_HEADER);
    }

    if (*directories <= RESOURCE_DIRECTORY) {
        return std::unexpected(ProgramError::NO_RESOURCES);
    }

    const std::size_t resource_at = optional_header + count_at + 4 + (RESOURCE_DIRECTORY * DIRECTORY_SIZE);
    const auto resource_rva = u32_at(program, resource_at);
    const auto resource_size = u32_at(program, resource_at + 4);
    if (!resource_rva || !resource_size) {
        return std::unexpected(ProgramError::TRUNCATED_HEADER);
    }

    std::vector<Section> sections;
    const std::size_t table = optional_header + *optional_size;
    for (std::size_t index = 0; index < *section_count; ++index) {
        const std::size_t header = table + (index * SECTION_HEADER_SIZE);
        const auto virtual_address = u32_at(program, header + SECTION_ADDRESS_AT);
        const auto raw_size = u32_at(program, header + SECTION_ADDRESS_AT + 4);
        const auto raw_offset = u32_at(program, header + SECTION_ADDRESS_AT + 8);
        if (!virtual_address || !raw_size || !raw_offset) {
            return std::unexpected(ProgramError::TRUNCATED_HEADER);
        }

        sections.push_back({.virtual_address = *virtual_address, .raw_size = *raw_size, .raw_offset = *raw_offset});
    }

    if (*resource_size == 0) {
        return std::unexpected(ProgramError::NO_RESOURCES);
    }

    const auto tree_at = file_offset(sections, *resource_rva, *resource_size, program.size());
    if (!tree_at) {
        return std::unexpected(ProgramError::NO_RESOURCES);
    }

    const auto tree = program.subspan(*tree_at, *resource_size);
    const auto types = tree_entry(tree, 0, type, ProgramError::NO_SUCH_RESOURCE).and_then(subdirectory);
    const auto named = types.and_then([&](std::uint32_t at) {
        return tree_entry(tree, at, Key{.id = id}, ProgramError::NO_SUCH_RESOURCE).and_then(subdirectory);
    });
    const auto language = named.and_then(
        [&](std::uint32_t at) { return tree_entry(tree, at, std::nullopt, ProgramError::BAD_RESOURCE_TREE); });
    if (!language) {
        return std::unexpected(language.error());
    }

    // The last level holds the data entry: its address and size.
    if ((*language & SUBDIRECTORY) != 0) {
        return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
    }

    const auto data_rva = u32_at(tree, *language);
    const auto data_size = u32_at(tree, std::size_t{*language} + 4);
    if (!data_rva || !data_size) {
        return std::unexpected(ProgramError::BAD_RESOURCE_TREE);
    }

    const auto data_at = file_offset(sections, *data_rva, *data_size, program.size());
    if (!data_at) {
        return std::unexpected(ProgramError::DATA_OUTSIDE_FILE);
    }

    return program.subspan(*data_at, *data_size);
}

}  // namespace

std::expected<std::span<const std::uint8_t>, ProgramError> program_resource(std::span<const std::uint8_t> program,
                                                                            std::uint32_t type, std::uint32_t id) {
    return find_resource(program, Key{.id = type}, id);
}

std::expected<std::span<const std::uint8_t>, ProgramError> program_resource(std::span<const std::uint8_t> program,
                                                                            std::string_view type, std::uint32_t id) {
    return find_resource(program, Key{.name = type}, id);
}

}  // namespace wh::assets
