// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::level_objects -- the theme objects of a DATA\Level\<theme>\Level.dir
// as WA.exe 3.8.1's landscape generator reads them (names, numbers and
// tokens as the game's record stream reads them), and the two 8x8-cell
// grids the loader derives from each object's picture: its coverage and its
// fit mask.
//
//   index.txt   object names, separated by any run of space, tab, CR or LF;
//               the list ends at the end of the record, at a token "!", or
//               after 32 names
//   <name>.inf  six unsigned decimal numbers separated the same way:
//               weight, drawing, second mask, collision mask, reserve, anchor
//   <name>.img  the object's picture
//
// There are no lines: CR, LF and CRLF are all just separators. Each name
// gives two objects, as drawn and mirrored. Only the generator that writes
// land.dat reads these records; the match never does, and reading them
// draws no random number.
#pragma once

#include <wh/assets/dir_archive.hh>
#include <wh/assets/pictures/image.hh>
#include <wh/assets/pictures/palette_registry.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace wh::assets {

inline constexpr std::string_view LEVEL_INDEX_RECORD = "index.txt";
inline constexpr std::size_t MAX_LEVEL_OBJECT_NAMES = 32;
// This library's limit on a theme's object pictures, both copies of each:
// 32 MB. A retail theme's are well under 1 MB; an index naming one large
// picture 32 times would otherwise take 32 * 2 * max_image_bytes.
inline constexpr std::uint64_t MAX_LEVEL_OBJECT_BYTES = 0x2000000;
inline constexpr std::size_t MAX_LEVEL_OBJECT_NAME = 31;  // a longer word goes on as the next name
inline constexpr std::size_t LEVEL_OBJECT_FIELD_COUNT = 6;
inline constexpr std::int32_t LEVEL_OBJECT_CELL_PIXELS = 8;
// The cells of the 1920 x 696 map the placing generators work on.
inline constexpr std::int32_t LEVEL_MAP_CELLS_WIDE = 240;
inline constexpr std::int32_t LEVEL_MAP_CELLS_HIGH = 87;

// The side of an object that must rest on terrain (field 6).
enum class ObjectAnchor : std::uint8_t {
    LEFT = 0,
    RIGHT = 1,
    TOP = 2,
    BOTTOM = 3,
};

// Field 2: how the object's art goes into the landscape as it is pasted.
enum class ObjectDrawing : std::uint8_t {
    BEHIND_TERRAIN,  // 0: only into empty landscape pixels (blit mode 3)
    OVER_TERRAIN,    // anything else: over it (blit mode 1)
};

// Per 8x8 cell: how much of it the picture covers.
enum class CoverageCell : std::uint8_t {
    EMPTY = '0',
    PARTIAL = '1',
    FULL = '2',
};

// Per 8x8 cell: what the map cell under it must be for the object to fit.
enum class FitCell : std::uint8_t {
    MUST_BE_EMPTY = '0',
    ANY = '1',  // anything but a reserved cell
    MUST_BE_SOLID = '2',
};

// ---- index.txt

enum class LevelIndexEnd : std::uint8_t {
    EMPTY_TOKEN,  // the end of the record, or a byte of 0x80 or more where a name should start
    END_MARKER,   // the token "!"
    NAME_LIMIT,   // 32 names
};

struct LevelIndex {
    std::vector<std::string> names;  // each up to its first NUL, so possibly ""
    LevelIndexEnd end = LevelIndexEnd::EMPTY_TOKEN;
    std::size_t bytes_read = 0;          // WA.exe never reads past this
    bool more_names_ignored = false;     // NAME_LIMIT and another name follows
    std::vector<std::size_t> cut_names;  // names cut at 31 bytes; the rest of the word is the next name
};

// Every byte sequence is some list of names to WA.exe, so this never fails.
[[nodiscard]] LevelIndex read_level_index(std::span<const std::uint8_t> record);

// ---- <name>.inf

struct LevelObjectNumbers {
    std::array<std::uint32_t, LEVEL_OBJECT_FIELD_COUNT> values{};  // modulo 2^32; a missing one is 0
    std::size_t bytes_read = 0;                                    // the rest is never read
    // The first byte that was neither a digit nor a separator; it ends its
    // number and every later one reads 0.
    std::optional<std::size_t> stopped_at;

    friend bool operator==(const LevelObjectNumbers&, const LevelObjectNumbers&) = default;
};

// Six unsigned numbers read in turn; never fails.
[[nodiscard]] LevelObjectNumbers read_level_object_numbers(std::span<const std::uint8_t> record);

struct LevelObjectInfo {
    std::int32_t weight = 0;  // the relative chance of being picked
    ObjectDrawing drawing = ObjectDrawing::BEHIND_TERRAIN;
    bool stamps_second_mask = false;     // field 3: into land.dat's third picture
    bool stamps_collision_mask = false;  // field 4: into land.dat's second picture
    bool reserves_cells = false;         // field 5: no later object may overlap it
    ObjectAnchor anchor = ObjectAnchor::BOTTOM;
    LevelObjectNumbers numbers;  // as read

    friend bool operator==(const LevelObjectInfo&, const LevelObjectInfo&) = default;
};

enum class LevelObjectInfoError : std::uint8_t {
    BAD_ANCHOR,  // field 6 over 3: the game fits the object wrongly, then slides it forever
};

[[nodiscard]] std::expected<LevelObjectInfo, LevelObjectInfoError> read_level_object_info(
    std::span<const std::uint8_t> record);

// The mirrored copy's anchor: LEFT and RIGHT swap.
[[nodiscard]] ObjectAnchor mirrored(ObjectAnchor anchor);

// ---- the cell grids

struct ObjectCells {
    std::int32_t wide = 0;  // (width + 7) / 8
    std::int32_t high = 0;  // (height + 7) / 8
    std::vector<CoverageCell> coverage;  // row by row
    std::vector<FitCell> fit;

    friend bool operator==(const ObjectCells&, const ObjectCells&) = default;
};

// An 8-bit picture flipped left to right, as the mirrored copy is drawn;
// the bytes past each row's width stay as they were. Other depths come back
// unchanged (read_level_objects refuses them).
[[nodiscard]] Image mirror_picture(const Image& picture);

// The coverage and fit grids of a picture (already mirrored for the mirrored
// copy). The cells start at the picture's left edge, so the mirrored copy's
// grids are not the mirror image of the first copy's when the width is not
// a multiple of 8.
[[nodiscard]] ObjectCells build_object_cells(const Image& picture, ObjectAnchor anchor);

// ---- a whole theme

struct LevelObject {
    std::string name;  // as written in index.txt
    bool mirrored = false;
    LevelObjectInfo info;  // the anchor already swapped for the mirrored copy
    Image picture;         // mirrored for the mirrored copy
    ObjectCells cells;
};

enum class LevelObjectsError : std::uint8_t {
    INDEX_MISSING,        // no index.txt (the game crashes)
    INFO_MISSING,         // a name without <name>.inf (likewise)
    IMAGE_MISSING,        // a name without <name>.img (the game crashes)
    RECORD_OUTSIDE_FILE,  // a record past the end of the archive
    IMAGE_UNREADABLE,     // the picture fails; image_error says why
    IMAGE_NOT_8_BIT,      // WA.exe's grids and mirror read 8-bit pixels; retail has no other
    BAD_ANCHOR,           // field 6 over 3
    TOO_LARGE,            // the pictures, both copies, over max_level_object_bytes (this library's limit)
};

struct LevelObjectsFailure {
    LevelObjectsError error = LevelObjectsError::INDEX_MISSING;
    std::string name;  // the index name, for all but INDEX_MISSING
    std::optional<ImageError> image_error;
};

// What the generator's theme step builds: two objects per name (as drawn,
// then mirrored), the pictures' colours added to `registry` in index order.
// WA.exe loads each picture twice; the second load adds nothing.
[[nodiscard]] std::expected<std::vector<LevelObject>, LevelObjectsFailure> read_level_objects(
    const DirArchive& level, PaletteRegistry& registry);

// ---- what the generator itself would fail on

enum class ObjectPlacementError : std::uint8_t {
    NO_WEIGHT,              // every weight 0: a division by zero in WA.exe
    WEIGHT_TOTAL_OVERFLOW,  // a negative weight or a total past INT32_MAX
    OBJECT_SPANS_MAP,       // an object exactly as many cells wide or high as the map: a division by zero
};

// Only matters when the generator places objects; an empty list is fine.
[[nodiscard]] std::expected<void, ObjectPlacementError> check_object_placement(
    std::span<const LevelObject> objects, std::int32_t map_cells_wide = LEVEL_MAP_CELLS_WIDE,
    std::int32_t map_cells_high = LEVEL_MAP_CELLS_HIGH);

}  // namespace wh::assets
