// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::land -- data\land.dat, the landscape WA.exe 3.8.1's generator
// writes before a match and the match reads back as it builds its
// landscape.
//
// Layout, little endian:
//   "LND\x1A" (never checked)  u32 file length  u32 width  u32 height
//   (the last three are read and dropped; the pictures carry the size)
//   u32 border flag  u32 water bottom percent  u32 theme art flag
//   u32 spawn point count, then per point s32 x, s32 y
//   three .img pictures back to back, read without pixel alignment: the
//   8-bit art (its colours go to the caller's registry), the 1-bit collision
//   mask and a second 1-bit mask
//   two directories, each a u8 length and that many bytes: the theme
//   ("Data\Level\Snow", whose Level.dir the landscape opens) and the water
//   ("Data\water\blue", for Water.dir).
// WA.exe keeps a mask only when it is 1-bit and otherwise stores none. The
// rows under the water line are cleared as the landscape is built, not
// here.
#pragma once

#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace wh::assets {

inline constexpr std::uint32_t LAND_MAGIC = 0x1A444E4C;  // "LND\x1A"
// A land.dat whose art pixels may be compressed. Only the Map editor reads
// one (read_editor_dat in editor_picture.hh); the match never does.
inline constexpr std::uint32_t LAND_RLE_MAGIC = 0x1B444E4C;  // "LND\x1B"
// The most spawn points the match's buffer holds as it reads land.dat: 301.
inline constexpr std::size_t MAX_LAND_SPAWN_POINTS = 301;
// This library's limit on each of land.dat's pictures, which are the map's
// size: WA.exe takes PNG maps to 32504 x 32600 pixels, a gigabyte the
// game cannot load (map.hh), and real maps pass max_image_bytes
// (one of 46 MB in the replay dataset). 256 MB, as default_max_map_pixels.
inline constexpr std::uint64_t MAX_LAND_IMAGE_BYTES = 0x10000000;

struct LandPoint {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const LandPoint&, const LandPoint&) = default;
};

struct Land {
    std::uint32_t magic = 0;
    std::uint32_t file_length = 0;
    std::uint32_t width = 0;   // dropped by WA.exe
    std::uint32_t height = 0;  // dropped by WA.exe
    // Wraps the map bounds when 0, clamps them when not.
    std::uint32_t border = 0;
    // The rows from height * (100 - percent) / 100 down are water.
    std::uint32_t water_bottom_percent = 0;
    // When not 0, the landscape takes soil.img and grass.img from the
    // theme's Level.dir (retail land.dat: 18).
    std::uint32_t theme_art_flag = 0;
    std::vector<LandPoint> spawn_points;
    Image art;
    std::optional<Image> collision;  // none unless 1-bit
    std::optional<Image> mask;       // none unless 1-bit
    std::string theme_directory;
    std::string water_directory;
};

enum class LandError : std::uint8_t {
    TRUNCATED_HEADER,       // the eight header words or the spawn points run past the file
    TOO_MANY_SPAWN_POINTS,  // over max_land_spawn_points (the game may crash past that)
    ART_UNREADABLE,         // the art picture fails (image_error says why)
    COLLISION_UNREADABLE,   // the collision mask fails (WA.exe crashes on it)
    MASK_UNREADABLE,        // the second mask fails (WA.exe crashes on it)
    TRUNCATED_DIRECTORY,    // a directory's bytes run past the file
};

struct LandFailure {
    LandError error = LandError::TRUNCATED_HEADER;
    std::optional<ImageError> image_error;  // for the three picture errors
};

// Reads land.dat. A file that ends before a directory's length byte gives
// an empty directory, as WA.exe's unchecked read does.
[[nodiscard]] std::expected<Land, LandFailure> read_land(std::span<const std::uint8_t> file, PaletteRegistry& registry);

enum class LandWriteError : std::uint8_t {
    ART_NOT_8_BIT,          // the writer's palette pass reads 8-bit pixels
    MASK_MISSING,           // a mask absent or not 1-bit: WA.exe always writes two 1-bit masks
    PICTURE_TOO_SHORT,      // a picture's pixels hold fewer than stride * height bytes
    UNREGISTERED_COLOUR,    // the art uses an index the registry never handed out (the game draws unset colours)
    TOO_MANY_SPAWN_POINTS,  // over max_land_spawn_points (read_land refuses them)
    DIRECTORY_TOO_LONG,     // over 255 bytes: WA.exe writes the length's low byte and every byte
};

// The land.dat writer: the header, the spawn points, the art palettised
// through `registry`, the collision mask and the second mask uncompressed,
// and the two directories. The magic, the file length and the width and
// height come from the art, not from `land`. The art's palette holds the
// registry's colours of the indices the art uses, lowest index first, and
// its pixels are their ranks from 1 (0 stays 0); the masks' rows are
// (width + 7) / 8 bytes. read_land of the result with a fresh registry
// gives the land back, and a land.dat WA.exe wrote, read with a fresh
// PaletteRegistry(1, 255), writes back to the same bytes.
[[nodiscard]] std::expected<std::vector<std::uint8_t>, LandWriteError> write_land(const Land& land,
                                                                                  const PaletteRegistry& registry);

}  // namespace wh::assets
