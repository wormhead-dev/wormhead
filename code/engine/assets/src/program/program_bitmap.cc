// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/assets/program/program_bitmap.hh>

#include <byte_stream.hh>

#include <wh/assets/program/program_resource.hh>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

namespace wh::assets {

namespace {

// The info header's fields a BMP file header's pixel offset needs.
constexpr std::size_t INFO_HEADER_SIZE = 40;
constexpr std::size_t BIT_COUNT_AT = 14;
constexpr std::size_t COMPRESSION_AT = 16;
constexpr std::uint32_t BI_BITFIELDS = 3;
constexpr std::size_t MASKS_SIZE = 12;  // red's, green's and blue's
constexpr std::size_t COLOURS_USED_AT = 32;
constexpr std::uint16_t MOST_TABLE_BITS = 8;
constexpr std::size_t COLOUR_SIZE = 4;

}  // namespace

std::expected<std::span<const std::uint8_t>, ProgramError> program_bitmap(std::span<const std::uint8_t> program,
                                                                          std::uint32_t id) {
    return program_resource(program, RT_BITMAP_TYPE, id);
}

std::vector<std::uint8_t> bmp_file_of(std::span<const std::uint8_t> resource) {
    std::size_t pixels = resource.size();
    const auto info_size = u32_at(resource, 0);
    const auto bits = u16_at(resource, BIT_COUNT_AT);
    const auto used = u32_at(resource, COLOURS_USED_AT);
    if (info_size && bits && used && resource.size() >= INFO_HEADER_SIZE) {
        std::uint64_t colours = *used;
        if (colours == 0 && *bits <= MOST_TABLE_BITS) {
            colours = std::uint64_t{1} << *bits;
        }

        const std::uint64_t masks =
            *info_size == INFO_HEADER_SIZE && u32_at(resource, COMPRESSION_AT) == BI_BITFIELDS ? MASKS_SIZE : 0;
        pixels = static_cast<std::size_t>(
            std::min<std::uint64_t>(*info_size + masks + (colours * COLOUR_SIZE), resource.size()));
    }

    const std::uint64_t file_size = BMP_FILE_HEADER_SIZE + resource.size();
    const std::uint64_t pixel_offset = BMP_FILE_HEADER_SIZE + pixels;
    std::vector<std::uint8_t> file{'B', 'M'};
    const auto put = [&file](std::uint64_t value, std::size_t bytes) {
        for (std::size_t byte = 0; byte < bytes; ++byte) {
            file.push_back(static_cast<std::uint8_t>((value >> (byte * 8)) & 0xFFU));
        }
    };
    put(file_size, 4);
    put(0, 4);
    put(pixel_offset, 4);
    file.insert(file.end(), resource.begin(), resource.end());
    return file;
}

}  // namespace wh::assets
