// SPDX-License-Identifier: GPL-3.0-or-later
// .pal files: a seek to 24 + 4 * first, a read of (last - first + 1) * 4
// bytes, last clamped to 255.
#include <wh/assets/pictures/palette_file.hh>

#include <algorithm>

namespace wh::assets {

namespace {

constexpr std::int32_t LAST_INDEX = 255;
constexpr std::size_t ENTRY_SIZE = 4;

// The read for a range already checked (0 <= first <= last <= 255).
PaletteFileRead read_entries(std::span<const std::uint8_t> file, std::int32_t first, std::int32_t last) {
    PaletteFileRead read;
    read.first = first;
    read.last = last;
    const std::size_t start = PALETTE_FILE_ENTRY_OFFSET + static_cast<std::size_t>(first) * ENTRY_SIZE;
    const std::size_t wanted = static_cast<std::size_t>(last - first + 1) * ENTRY_SIZE;
    const std::size_t available = file.size() > start ? std::min(wanted, file.size() - start) : 0;
    const auto bytes = file.subspan(std::min(start, file.size()), available);
    const std::size_t complete = bytes.size() / ENTRY_SIZE;
    for (std::size_t index = 0; index < complete; ++index) {
        const auto entry = bytes.subspan(index * ENTRY_SIZE, ENTRY_SIZE);
        read.entries[static_cast<std::size_t>(first) + index] =
            PaletteFileEntry{Rgb{entry[0], entry[1], entry[2]}, entry[3]};
    }

    read.partial_entry_bytes = bytes.size() % ENTRY_SIZE;
    return read;
}

}  // namespace

std::expected<PaletteFileRead, PaletteFileError> read_palette_file(std::span<const std::uint8_t> file,
                                                                   std::int32_t first, std::int32_t last) {
    last = std::min(last, LAST_INDEX);

    if (first < 0 || last < first) {
        return std::unexpected(PaletteFileError::BAD_RANGE);
    }

    return read_entries(file, first, last);
}

std::expected<std::array<Rgb, PALETTE_FILE_ENTRIES>, ScreenPaletteError> read_screen_palette(
    std::span<const std::uint8_t> file) {
    const PaletteFileRead read = read_entries(file, 0, LAST_INDEX);
    std::array<Rgb, PALETTE_FILE_ENTRIES> colours{};

    for (std::size_t index = 0; index < PALETTE_FILE_ENTRIES; ++index) {
        const auto& entry = read.entries[index];
        if (!entry) {
            return std::unexpected(ScreenPaletteError::SHORT_FILE);
        }

        colours[index] = entry->colour;
    }

    return colours;
}

}  // namespace wh::assets
