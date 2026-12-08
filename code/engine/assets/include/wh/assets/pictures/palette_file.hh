// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::palette_file -- the .pal files of WA.exe 3.8.1's front end
// (WA\graphics\palettes and a few others), as the game reads them.
//
// The files are RIFF "PAL " palettes, but WA.exe parses none of that: it
// seeks to file offset 24, where a 256-colour file's entries start, and reads
// entries first..last of {red, green, blue, flags}. A short file leaves the
// caller's bytes in place (the screens start from zeros, so a missing or
// short palette shows black).
#pragma once

#include <wh/assets/pictures/rgb.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>

namespace wh::assets {

inline constexpr std::size_t PALETTE_FILE_ENTRY_OFFSET = 24;
inline constexpr std::size_t PALETTE_FILE_ENTRIES = 256;

// A PALETTEENTRY: the colour and a flags byte (0 in every retail file).
struct PaletteFileEntry {
    Rgb colour;
    std::uint8_t flags = 0;

    friend bool operator==(const PaletteFileEntry&, const PaletteFileEntry&) = default;
};

struct PaletteFileRead {
    // The entries the file supplied; the others keep the caller's bytes.
    std::array<std::optional<PaletteFileEntry>, PALETTE_FILE_ENTRIES> entries{};
    std::int32_t first = 0;
    std::int32_t last = 0;            // clamped to 255
    std::size_t partial_entry_bytes = 0;  // 1-3 bytes of the next entry were also copied
};

enum class PaletteFileError : std::uint8_t {
    BAD_RANGE,  // first negative (the seek throws) or last below first (the read size wraps)
};

// A .pal file's entries first..last (the front end asks for 0..255,
// the water palette for 0x78..0x7F).
[[nodiscard]] std::expected<PaletteFileRead, PaletteFileError> read_palette_file(std::span<const std::uint8_t> file,
                                                                                 std::int32_t first = 0,
                                                                                 std::int32_t last = 255);

enum class ScreenPaletteError : std::uint8_t {
    SHORT_FILE,  // fewer than 256 entries after offset 24
};

// All 256 colours, as a screen palette needs them.
[[nodiscard]] std::expected<std::array<Rgb, PALETTE_FILE_ENTRIES>, ScreenPaletteError> read_screen_palette(
    std::span<const std::uint8_t> file);

}  // namespace wh::assets
