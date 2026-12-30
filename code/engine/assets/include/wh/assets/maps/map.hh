// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::map -- WA.exe 3.8.1's map files: the map header every format
// shares, the PNG maps of User\SavedLevels and the map editor, the .thm
// container a match and a replay load, the editor's .lev and .cus, the
// terrain and image landscape tables, and DATA\ImgHoles.
//
// The map header, 40 bytes, little endian (the map editor writes it):
//   u32 seed               generated maps: the outline seed; PNG maps: the
//                          island generator's object seed
//   u32 object_seed        generated maps: the object seed
//   i32 cavern
//   i32 variant            the preset outline, 0..3; -1 for an imported picture
//   i32 no_indestructible_border   0 gives the match an indestructible border
//   i32 objects_percent, bridges_percent, water_percent
//   u32 terrain_word       low 16 bits the terrain index, high 16 bits a signed
//                          version: "Tools" (26) was inserted into the list
//   i32 reserved           written 0
// In a map chunk an u16 spawn quota may follow; 18 when it does not.
//
// The formats:
//   PNG   an 8-bit palette PNG with the header in a "waLV" chunk ("w2lv",
//         exactly 40 bytes, is the older name). WA.exe reads it through the
//         libpng 1.4.19 and zlib 1.2.11 it links; this library follows that
//         read: chunk order, CRCs, which faults are errors and which are
//         warnings, and their texts (libpng's, or zlib's own for a bad
//         stream). Pixels stay raw palette indices, one byte each.
//   .thm  data\current.thm, data\playback.thm and a replay's map block: u32
//         type (1 a drawn map's 1-bit picture, 2 generated, 3 PNG), then the
//         header (types 1 and 2) or the PNG (type 3).
//   .lev  the editor's generated map: the header alone.
//   .bit  the editor's drawn map: the header, then the picture, as in a .thm
//         of type 1 after its type.
//   .cus  the editor's colour map: the header, 64 colours as B, G, R, 0,
//         then 1920 x 696 pixels.
// Image landscapes (DATA\Image\<name>.img) are .img pictures, read with
// read_image and PixelAlignment::NONE; DATA\ImgHoles\<name>.bin holds, for
// each of 1840 generator draws, how many worm spawn points the image gets.
//
// The editor's own .img and .dat readers are in editor_picture.hh.
#pragma once

#include <wh/assets/pictures/paletted_picture.hh>
#include <wh/assets/pictures/rgb.hh>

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

inline constexpr std::size_t MAP_HEADER_BYTES = 40;
inline constexpr std::size_t MAP_CHUNK_CAPACITY = 42;  // the header and the spawn quota
inline constexpr std::uint16_t DEFAULT_SPAWN_QUOTA = 18;
inline constexpr std::uint16_t MAX_SPAWN_QUOTA = 300;
inline constexpr std::size_t TERRAIN_COUNT = 29;
inline constexpr std::uint32_t INSERTED_TERRAIN = 26;  // "Tools"
// The size of every map before PNG maps: .lev, .cus and .thm type 1.
inline constexpr std::uint32_t CLASSIC_MAP_WIDTH = 1920;
inline constexpr std::uint32_t CLASSIC_MAP_HEIGHT = 696;
inline constexpr std::size_t IMAGE_LANDSCAPE_COUNT = 52;
inline constexpr std::size_t IMGHOLES_DRAWS = 1840;
inline constexpr std::uint8_t IMGHOLES_MIN_SPAWNS = 18;
// This library's limit on a PNG map's width * height. The largest map the
// game accepts, 32504 x 32600, is a gigabyte, which it cannot load. 256 M
// pixels is 4096 x 65536.
inline constexpr std::uint64_t DEFAULT_MAX_MAP_PIXELS = 0x10000000;

// ------------------------------------------------------------------ terrain

struct TerrainRef {
    std::uint32_t index = 0;  // into terrain_names()
    std::int32_t version = 0;  // -2..1 in a header the game accepts

    friend bool operator==(const TerrainRef&, const TerrainRef&) = default;
};

// The 29 terrains, by index: "-Beach" .. "Urban".
[[nodiscard]] std::span<const std::string_view, TERRAIN_COUNT> terrain_names();
[[nodiscard]] std::optional<std::string_view> terrain_name(std::uint32_t index);

// The terrain a header names: files of version 0 predate "Tools" and skip
// it.
[[nodiscard]] TerrainRef unpack_terrain(std::uint32_t terrain_word);
// The word the editor writes for a terrain, given the version of the map it
// edits; the word's high half is the version it stores. Only "Tools" gets
// version 1, so readers that ignore the version see the list they know.
[[nodiscard]] std::uint32_t pack_terrain(TerrainRef terrain);
// The terrain of a .lev or .bit file, dated by its last-write time as a
// Windows FILETIME: a version-0 file written before 2002-08-08 is version
// -1, and one before 1999-04-23 naming raw index 26 is version -2 with
// terrain 26.
[[nodiscard]] TerrainRef date_legacy_terrain(std::uint32_t terrain_word, std::uint64_t last_write_time);

// ------------------------------------------------------------------- header

struct MapHeader {
    std::uint32_t seed = 0;
    std::uint32_t object_seed = 0;
    std::int32_t cavern = 0;
    std::int32_t variant = 0;
    std::int32_t no_indestructible_border = 0;
    std::int32_t objects_percent = 0;
    std::int32_t bridges_percent = 0;
    std::int32_t water_percent = 0;
    std::uint32_t terrain_word = 0;
    std::int32_t reserved = 0;
    std::uint16_t spawn_quota = DEFAULT_SPAWN_QUOTA;

    [[nodiscard]] TerrainRef terrain() const { return unpack_terrain(terrain_word); }

    friend bool operator==(const MapHeader&, const MapHeader&) = default;
};

[[nodiscard]] MapHeader read_map_header(std::span<const std::uint8_t, MAP_HEADER_BYTES> bytes,
                                        std::uint16_t spawn_quota = DEFAULT_SPAWN_QUOTA);
[[nodiscard]] std::array<std::uint8_t, MAP_HEADER_BYTES> write_map_header(const MapHeader& header);
// The waLV chunk the editor writes: the header, then nothing for quota 18,
// the quota's low byte below 256, else the u16.
[[nodiscard]] std::vector<std::uint8_t> write_map_chunk(const MapHeader& header);

enum class MapHeaderProblem : std::uint8_t {
    VERSION_OUT_OF_RANGE,   // not -2..1
    TERRAIN_OUT_OF_RANGE,   // 29 or more
    SPAWN_QUOTA_TOO_LARGE,  // over 300
    RESERVED_NOT_ZERO,      // with a version of 0 or more
};

// Whether the game accepts a .thm's header.
[[nodiscard]] std::optional<MapHeaderProblem> check_map_header(const MapHeader& header);

// --------------------------------------------------------------- PNG maps

enum class MapReadMode : std::uint8_t {
    MATCH,   // a match's map and the editor's reload: the map chunk is required
    EDITOR,  // the map editor: any 8-bit palette PNG, recoloured for the editor
};

enum class MapChunkName : std::uint8_t {
    WALV,  // "waLV", 40 bytes or more
    W2LV,  // "w2lv", exactly 40 bytes: what the network sends peers below version 42
};

enum class MapPngError : std::uint8_t {
    NOT_A_PNG,               // no PNG signature
    PNG_ERROR,               // libpng stopped; MapPngFailure::png_message says why
    MISSING_MAP_CHUNK,       // match: no map chunk before the image data
    MAP_CHUNK_OVERFLOW,      // match: a waLV over 42 bytes, or a spawn quota over 300
    PARTIAL_TRANSPARENCY,    // editor: a tRNS alpha other than 0 or 255
    TRNS_WITHOUT_PALETTE,    // editor: a grey or RGB picture with tRNS (WA.exe reads address 0)
    NOT_8BIT_PALETTE,        // not 8-bit palette, or interlaced
    SIZE_TOO_SMALL,          // under 640 x 32
    SIZE_TOO_BIG,            // 32512 wide or 32608 high
    ISLAND_TOO_BIG,          // match: 28416 wide or 30560 high without the cavern flag
    SIZE_NOT_MULTIPLE_OF_8,
    FIRST_COLOUR_NOT_BLACK,  // match: palette entry 0 must be 0, 0, 0
    TOO_MANY_COLOURS,        // match: over 113 palette entries
    TOO_MANY_COLOURS_WITHOUT_TRANSPARENCY,  // editor: over 112 entries, no tRNS 0 and no black
    LARGE_MAP_DECLINED,      // editor: LARGE_MAP_WARNING answered no
    TOO_LARGE,               // over MapPngOptions::max_pixels (this library's limit)
};

struct MapPngFailure {
    MapPngError error = MapPngError::NOT_A_PNG;
    std::string png_message{};          // PNG_ERROR: the text libpng hands WA's error function
    std::vector<std::string> warnings{};  // libpng's warnings up to the failure
};

// What the game's size checks say of a map of `width` x `height`: none when
// a match plays it, at least 640 x 32, under 32512 x 32608, under 28416 x
// 30560 unless it is a cavern, in steps of 8.
[[nodiscard]] std::optional<MapPngError> map_size_error(std::uint32_t width, std::uint32_t height, bool cavern);

// What the game's PNG map reader returns for a failure: 2 for the signature, 1
// for most checks and, in a match, for any libpng error, -1 for a libpng error
// in the editor (which has shown it already), 5..10 for the editor's palette
// and the size checks. Nothing where WA.exe crashes or this library's limit
// stops first.
[[nodiscard]] std::optional<std::int32_t> original_result(const MapPngFailure& failure, MapReadMode mode);

struct MapPngOptions {
    MapReadMode mode = MapReadMode::MATCH;
    // The editor gives a picture without a map chunk a header seeded from
    // four calls to the C library's rand(); this is its state.
    std::uint32_t rand_state = 1;
    // The editor asks LARGE_MAP_WARNING above this many pixels: WA.exe's
    // Options\MapAreaWarnLimit, 2^23 unless the player moved its slider.
    // None never asks.
    std::optional<std::uint64_t> large_map_area{};
    bool accept_large_map = true;
    // The answer to CM_MAP_TRANSPARENCY: make the black entry transparent.
    bool use_black_as_transparent = false;
    std::uint64_t max_pixels = DEFAULT_MAX_MAP_PIXELS;
};

struct MapPicture {
    MapHeader header{};
    // The chunk the header came from, and its size; none when the editor
    // made the header up.
    std::optional<MapChunkName> chunk{};
    std::size_t chunk_size = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    // Match: the PNG's palette, 0, 0, 0 past it. Editor: the transparent
    // entry and entry 0 swapped, entry 0 then set to 0, 0, 0.
    std::array<Rgb, 256> palette{};
    // Match: the PNG's palette entries. Editor: the highest pixel value + 1.
    std::uint16_t palette_count = 0;
    // Editor: the entry swapped with 0 (the palette size when the editor
    // added a slot for it). Match: 0.
    std::uint8_t transparent_index = 0;
    std::vector<std::uint8_t> pixels{};  // width * height, one row after another
    std::vector<std::string> warnings{};  // libpng's (the editor shows each in a box)
    bool asked_large_map = false;
    bool asked_transparency = false;
    std::uint32_t rand_state = 0;  // MapPngOptions::rand_state after the editor's draws

    friend bool operator==(const MapPicture&, const MapPicture&) = default;
};

// A PNG map read from a whole file.
[[nodiscard]] std::expected<MapPicture, MapPngFailure> read_map_png(std::span<const std::uint8_t> file,
                                                                    const MapPngOptions& options = {});

// The size of each IDAT chunk the editor's PNG has but the last: the
// compression buffer WA.exe's libpng sets, 0x3C00 where stock libpng has
// 8192.
inline constexpr std::size_t MAP_PNG_IDAT_BYTES = 0x3C00;

// A colour map's PNG without its header: the bytes write_map_png puts
// before the waLV chunk and after it. The rows are deflated once, so a new
// header only writes that small chunk again.
struct MapPngImage {
    std::vector<std::uint8_t> before_header;  // the signature and IHDR
    std::vector<std::uint8_t> after_header;   // PLTE, tRNS, the IDATs and IEND

    friend bool operator==(const MapPngImage&, const MapPngImage&) = default;
};

// The PNG the Map editor writes for a colour map, less its header: IHDR (8
// bits, a palette); PLTE and tRNS of the picture's palette_count entries
// (entry 0 transparent); the rows unfiltered at zlib level 9, in IDATs of
// MAP_PNG_IDAT_BYTES; and IEND. None when the pixels are not width * height
// or the palette has over 256 entries.
[[nodiscard]] std::optional<MapPngImage> write_map_png_image(const MapPicture& picture);
// The whole PNG: `image` with `header` in a waLV chunk (write_map_chunk)
// right after IHDR.
[[nodiscard]] std::vector<std::uint8_t> write_map_png(const MapHeader& header, const MapPngImage& image);
// The same, of the picture and its own header.
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_map_png(const MapPicture& picture);

// -------------------------------------------------------------------- .thm

enum class ThmType : std::uint32_t {
    DRAWN = 1,  // a 1920 x 696 1-bit LTRI picture after the header
    GENERATED = 2,    // the header alone: the generator makes the map
    PNG = 3,          // a PNG map after the type
};

enum class ThmError : std::uint8_t {
    SHORT_TYPE,            // under 4 bytes
    SHORT_HEADER,          // types other than PNG: under 44 bytes
    UNKNOWN_TYPE,
    SHORT_LTRI_HEADER,     // DRAWN: the LTRI header is cut short
    NOT_LTRI,              // DRAWN: no "LTRI" at offset 44
    LTRI_NOT_1920X696X1,   // DRAWN: another size or depth
    LTRI_HEADER_MISMATCH,  // DRAWN: one of the other fields WA.exe checks
    PNG,                   // the PNG did not read; ThmFailure::png says why
    INVALID_HEADER,        // check_map_header refused it; ThmFailure::header_problem says why
};

struct ThmFailure {
    ThmError error = ThmError::SHORT_TYPE;
    std::optional<MapPngFailure> png{};
    std::optional<MapHeaderProblem> header_problem{};
};

struct ThmFile {
    ThmType type = ThmType::GENERATED;
    MapHeader header{};
    std::optional<MapPicture> picture{};  // PNG
    // DRAWN: the LTRI file from offset 44, which WA.exe hands to its
    // imaging library. This library does not decode it.
    std::vector<std::uint8_t> ltri_picture{};
};

// A .thm as the game loads it, without its preview cache.
[[nodiscard]] std::expected<ThmFile, ThmFailure> read_thm(std::span<const std::uint8_t> file);

// data\current.thm as WA.exe writes a generated map: its type as a
// little-endian word, then the header, 44 bytes in all.
[[nodiscard]] std::vector<std::uint8_t> write_generated_thm(const MapHeader& header);

// data\current.thm as WA.exe writes a drawn map: its type as a little-endian
// word, the header, then `ltri_picture`, the LTRI file of the classic map's
// land (ltri::encode).
[[nodiscard]] std::vector<std::uint8_t> write_drawn_thm(const MapHeader& header,
                                                        std::span<const std::uint8_t> ltri_picture);

// The type word a data\current.thm starts with.
inline constexpr std::size_t THM_TYPE_BYTES = 4;

// data\current.thm as the Map editor's OK writes a colour map: its type as a
// little-endian word, then write_map_png's PNG.
[[nodiscard]] std::vector<std::uint8_t> write_png_thm(const MapHeader& header, const MapPngImage& image);
[[nodiscard]] std::optional<std::vector<std::uint8_t>> write_png_thm(const MapPicture& picture);

// The PNG of a data\current.thm of type PNG, as the game seeks past
// the type to read it, not yet read; none for another type or a file under
// 4 bytes.
[[nodiscard]] std::optional<std::span<const std::uint8_t>> thm_png(std::span<const std::uint8_t> thm);

// For a map file: the oldest logic version that plays `map`, as the host
// keeps it for its lobby, or -2 or -4 for the two kinds of terrain older
// builds take. The first that holds: a generator version (the PNG's spawn
// quota) of 256 or more gives 203; water over 50 gives 72; a PNG within
// 2048 of the tallest map (32600, the whole of it for a cavern) gives 60; a
// version over 32 gives 58, over 18 gives 53; a PNG of another size than
// 1920 x 696 gives 52, or 50 when its width is a multiple of 64 from 1920
// and its height of 232. Else the terrain's version decides: 1 and up gives
// 43, -1 gives -2, -2 gives -4, and at 0 a PNG gives 4, or 16 over 65
// colours, when it has the classic version and at most 97 colours, else
// 42; any other map gives -1.
[[nodiscard]] std::int32_t oldest_map_version(const ThmFile& map);

// ---------------------------------------------------------- .lev and .cus

enum class EditorMapError : std::uint8_t {
    SHORT_HEADER,   // under 40 bytes (the game keeps unset bytes)
    TRUNCATED_CUS,  // under 40 + 0x100 + 1920 * 696 bytes (the game keeps unset bytes)
};

// The map editor's .lev reader: the header, quota 18. The caller dates the
// terrain with date_legacy_terrain as WA.exe does.
[[nodiscard]] std::expected<MapHeader, EditorMapError> read_lev(std::span<const std::uint8_t> file);

struct CusMap {
    MapHeader header{};  // quota 0
    // 1920 x 696, palette entries 1..64 from the file, a count of 65.
    PalettedPicture picture{};
};

// The map editor's .cus reader; nothing is checked.
[[nodiscard]] std::expected<CusMap, EditorMapError> read_cus(std::span<const std::uint8_t> file);

// --------------------------------------------------------- image landscapes

struct ImageLandscape {
    std::string_view name{};  // DATA\Image\<name>.img, DATA\ImgHoles\<name>.bin
    // Copied into the match settings beside the name; set for Horny, Junk
    // and Tech. Its reader is not traced.
    bool settings_flag = false;
};

// The 52 image landscapes, in the order the host screen lists them.
[[nodiscard]] std::span<const ImageLandscape, IMAGE_LANDSCAPE_COUNT> image_landscapes();
// "%s\Image\%s.img" for the data folder and an image name.
[[nodiscard]] std::string image_landscape_path(std::string_view data_folder, std::string_view name);
// "data\ImgHoles\%s.bin".
[[nodiscard]] std::string imgholes_path(std::string_view name);

struct ImgHolesPick {
    std::uint32_t seed = 0;
    std::optional<std::uint16_t> draw{};  // the chosen draw; none when `random` became the seed
};

// The next map seed for an image landscape: a seed whose first generator
// draw lands on one of the draws the .bin gives 18 spawn points or more,
// chosen by `random` (random bytes from Windows, or the time). A table
// under 1840 bytes, or one with no such draw, makes `random` itself the
// seed. One LCG step (x 1664525 + 1013904223) later the state's low word is
// random's and its high word is draw + 1840 * (quotient mod 36).
[[nodiscard]] ImgHolesPick pick_image_map_seed(std::span<const std::uint8_t> table, std::uint32_t random);

}  // namespace wh::assets
