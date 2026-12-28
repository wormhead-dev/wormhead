// SPDX-License-Identifier: GPL-3.0-or-later
// read_map_png: the PNG map read over the part of libpng 1.4.19 it reaches,
// as WA.exe builds and calls it, and the stock zlib 1.2.11 it links.
// libpng's chunk walk is reproduced here function by function; inflate is
// zlib's own (1.3.2 here, whose inflate() reads a zlib stream as 1.2.11's
// does), fed the way libpng feeds it, because where a stream ends and how
// it fails decide whether a map loads.
#include <wh/assets/maps/map.hh>
#include <wh/ids/ascii.hh>

#include <algorithm>
#include <format>
#include <span>
#include <stdexcept>
#include <utility>
#include <zlib.h>

namespace wh::assets {

namespace {

constexpr std::array<std::uint8_t, 8> PNG_SIGNATURE{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A};

// libpng as WA.exe builds it.
constexpr std::uint32_t COMPRESSION_BUFFER_BYTES = 0x3C00;  // zbuf_size; stock libpng has 8192
constexpr std::uint32_t USER_SIZE_LIMIT = 1000000;          // user_width_max, user_height_max
constexpr std::uint32_t CHUNK_CACHE_START = 0x7FFF;         // user_chunk_cache_max
constexpr std::uint32_t UINT31_MAX = 0x7FFFFFFF;            // png_get_uint_31
constexpr std::uint32_t ARCHITECTURE_WIDTH_LIMIT = 0x1FFFFFF8;  // png_check_IHDR
constexpr std::uint32_t IHDR_BYTES = 13;
constexpr std::uint32_t MAX_PALETTE_BYTES = 0x300;
constexpr std::uint32_t MAX_PALETTE_ENTRIES = 256;
constexpr std::uint8_t ANCILLARY_BIT = 0x20;  // bit 5 of a chunk name's first letter: lower case

// The game's checks of a PNG map.
constexpr std::uint32_t MIN_WIDTH = 640;
constexpr std::uint32_t MIN_HEIGHT = 32;
constexpr std::uint32_t CAVERN_WIDTH_LIMIT = 0x7F00;
constexpr std::uint32_t CAVERN_HEIGHT_LIMIT = 0x7F60;
constexpr std::uint32_t ISLAND_WIDTH_LIMIT = 0x6F00;
constexpr std::uint32_t ISLAND_HEIGHT_LIMIT = 0x7760;
constexpr std::uint32_t SIZE_STEP = 8;
constexpr std::size_t MATCH_MAX_COLOURS = 0x71;
constexpr std::size_t EDITOR_MAX_COLOURS_WITHOUT_ALPHA = 0x70;
constexpr std::uint8_t OPAQUE_ALPHA = 0xFF;

// The header buffer's fields the map chunk's reader and the game write.
constexpr std::size_t CAVERN_OFFSET = 0x08;
constexpr std::size_t SPAWN_QUOTA_OFFSET = 0x28;

// The editor's header for a picture without a map chunk.
constexpr std::uint32_t RAND_MULTIPLIER = 214013;  // MSVC's rand()
constexpr std::uint32_t RAND_INCREMENT = 2531011;
constexpr std::uint32_t RAND_VALUE_MASK = 0x7FFF;
constexpr std::int32_t IMPORTED_VARIANT = -1;
constexpr std::uint32_t IMPORTED_TERRAIN_WORD = 0x10000;  // terrain 0, version 1

using ChunkName = std::array<std::uint8_t, 4>;
constexpr ChunkName IHDR_CHUNK{'I', 'H', 'D', 'R'};
constexpr ChunkName PLTE_CHUNK{'P', 'L', 'T', 'E'};
constexpr ChunkName IDAT_CHUNK{'I', 'D', 'A', 'T'};
constexpr ChunkName IEND_CHUNK{'I', 'E', 'N', 'D'};
constexpr ChunkName TRNS_CHUNK{'t', 'R', 'N', 'S'};
constexpr ChunkName WALV_CHUNK{'w', 'a', 'L', 'V'};
constexpr ChunkName W2LV_CHUNK{'w', '2', 'l', 'v'};

enum class PngColourType : std::uint8_t {
    GREY = 0,
    RGB = 2,
    PALETTE = 3,
    GREY_ALPHA = 4,
    RGB_ALPHA = 6,
};
constexpr std::uint8_t COLOUR_TYPE_COLOUR_BIT = 2;  // set for palette and RGB pictures

enum class PngFilter : std::uint8_t {
    NONE = 0,
    SUB = 1,
    UP = 2,
    AVERAGE = 3,
    PAETH = 4,
};

bool is(std::uint8_t raw, PngColourType type) { return raw == std::to_underlying(type); }

// png_error: libpng longjmps back into the game's reader. The read throws this
// and read_map_png catches it, so nothing below returns from a failed read.
struct PngAbort : std::runtime_error {
    using std::runtime_error::runtime_error;
};

int magnitude(int value) { return value < 0 ? -value : value; }

// The Paeth predictor of png_read_filter_row: whichever of left, up and
// up-left is nearest to left + up - up_left, ties to left, then up.
int paeth_predictor(int left, int up, int up_left) {
    const int distance_to_left = magnitude(up - up_left);
    const int distance_to_up = magnitude(left - up_left);
    const int distance_to_up_left = magnitude(up - up_left + left - up_left);
    if (distance_to_left <= distance_to_up && distance_to_left <= distance_to_up_left) {
        return left;
    }

    if (distance_to_up <= distance_to_up_left) {
        return up;
    }

    return up_left;
}

bool is_letter(std::uint8_t byte) { return ids::ascii_letter(static_cast<char>(byte)); }

std::uint32_t big_endian_u32(std::span<const std::uint8_t> bytes) {
    return (static_cast<std::uint32_t>(bytes[0]) << 24) | (static_cast<std::uint32_t>(bytes[1]) << 16) |
           (static_cast<std::uint32_t>(bytes[2]) << 8) | static_cast<std::uint32_t>(bytes[3]);
}

std::uint32_t update_crc(std::uint32_t crc, std::span<const std::uint8_t> bytes) {
    return static_cast<std::uint32_t>(crc32(crc, bytes.data(), static_cast<uInt>(bytes.size())));
}

// png_format_buffer: the chunk's name, any byte but a letter as [XX], then
// ": " and the message.
std::string chunk_message(const ChunkName& name, std::string_view message) {
    std::string text;

    for (const std::uint8_t byte : name) {
        if (is_letter(byte)) {
            text.push_back(static_cast<char>(byte));
        } else {
            text += std::format("[{:02X}]", byte);
        }
    }

    return std::format("{}: {}", text, message);
}

// What the game's map chunk callback fills: the 42-byte header buffer and
// the found flag the game checks.
struct MapChunkSlot {
    std::array<std::uint8_t, MAP_CHUNK_CAPACITY> buffer{};
    bool found = false;
    bool overflow = false;  // over 42 bytes, or a quota over 300
    MapChunkName name = MapChunkName::WALV;
    std::size_t size = 0;

    // The editor's branch for big pictures: a dword.
    void set_cavern() {
        buffer[CAVERN_OFFSET] = 1;
        std::ranges::fill(std::span(buffer).subspan(CAVERN_OFFSET + 1, 3), std::uint8_t{0});
    }

    void set_spawn_quota(std::uint16_t quota) {
        buffer[SPAWN_QUOTA_OFFSET] = static_cast<std::uint8_t>(quota);
        buffer[SPAWN_QUOTA_OFFSET + 1] = static_cast<std::uint8_t>(quota >> 8);
    }

    [[nodiscard]] std::uint16_t spawn_quota() const {
        return static_cast<std::uint16_t>(buffer[SPAWN_QUOTA_OFFSET] | (buffer[SPAWN_QUOTA_OFFSET + 1] << 8));
    }

    // The map chunk callback: whether it takes the chunk.
    bool take(const ChunkName& chunk, std::span<const std::uint8_t> data) {
        const bool w2lv = chunk == W2LV_CHUNK && data.size() == MAP_HEADER_BYTES;
        const bool walv = chunk == WALV_CHUNK && data.size() >= MAP_HEADER_BYTES;
        if (!w2lv && !walv) {
            return false;
        }

        // A later map chunk is left to libpng, which keeps it unused.
        if (found) {
            return false;
        }

        set_spawn_quota(DEFAULT_SPAWN_QUOTA);
        found = true;
        overflow = data.size() > MAP_CHUNK_CAPACITY;
        std::ranges::copy(data.first(std::min(data.size(), MAP_CHUNK_CAPACITY)), buffer.begin());

        // A 41-byte chunk replaces the quota's low byte only; the high byte stays 18's 0.
        if (spawn_quota() > MAX_SPAWN_QUOTA) {
            overflow = true;
        }

        name = w2lv ? MapChunkName::W2LV : MapChunkName::WALV;
        size = data.size();
        return true;
    }

    [[nodiscard]] MapHeader header() const {
        return read_map_header(std::span(buffer).first<MAP_HEADER_BYTES>(), spawn_quota());
    }
};

// What png_read_info leaves in the info struct.
struct PngInfo {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::uint8_t bit_depth = 0;
    std::uint8_t colour_type = 0;
    std::uint8_t compression = 0;
    std::uint8_t filter = 0;
    std::uint8_t interlace = 0;
    std::optional<std::vector<Rgb>> palette{};
    bool has_trns = false;
    // Palette pictures: one alpha per entry. png_get_tRNS gives grey and
    // RGB pictures no alpha array, only num_trans = 1.
    std::vector<std::uint8_t> trns_alpha{};
    std::uint32_t num_trans = 0;
};

// The parts of libpng 1.4.19 the game's reader reaches, with WA's settings: an
// error and a warning function, unknown chunks kept ALWAYS and handed to a
// user chunk callback (the map chunk), no transforms, default CRC handling.
// The input starts after the signature (png_set_sig_bytes(8)).
class PngReader {
public:
    PngReader(std::span<const std::uint8_t> input, MapChunkSlot& map_chunk, std::vector<std::string>& warnings)
        : input_(input)
        , map_chunk_(map_chunk)
        , warnings_(warnings)
        , compression_buffer_(COMPRESSION_BUFFER_BYTES) {
        // inflateInit fails only when it cannot allocate its state; inflate
        // then returns Z_STREAM_ERROR, which ends the read as a decompression
        // error.
        static_cast<void>(inflateInit(&stream_));
    }

    ~PngReader() { inflateEnd(&stream_); }

    PngReader(const PngReader&) = delete;
    PngReader& operator=(const PngReader&) = delete;

    [[nodiscard]] const PngInfo& info() const { return info_; }

    // png_read_info: every chunk up to the first IDAT.
    void read_info() {
        for (;;) {
            const std::uint32_t length = read_chunk_header();

            if (chunk_ == IHDR_CHUNK) {
                handle_ihdr(length);
            } else if (chunk_ == IEND_CHUNK) {
                handle_iend(length);
            } else if (chunk_ == PLTE_CHUNK) {
                handle_plte(length);
            } else if (chunk_ == IDAT_CHUNK) {
                if (!have_ihdr_) {
                    error("Missing IHDR before IDAT");
                }

                if (is(info_.colour_type, PngColourType::PALETTE) && !have_plte_) {
                    error("Missing PLTE before IDAT");
                }

                idat_remaining_ = length;
                have_idat_ = true;
                return;
            } else if (chunk_ == TRNS_CHUNK) {
                handle_trns(length);
            } else {
                handle_unknown(length);
            }
        }
    }

    // png_read_image for what the game reads: one pass, one byte per pixel.
    // The rows are appended as they decode.
    [[nodiscard]] std::vector<std::uint8_t> read_image() {
        const std::size_t row_bytes = info_.width;
        std::vector<std::uint8_t> pixels;
        // The filter byte, then the row; png_read_start_row zeroes the previous row.
        std::vector<std::uint8_t> row(row_bytes + 1);
        std::vector<std::uint8_t> previous(row_bytes + 1);

        for (std::uint32_t y = 0; y < info_.height; ++y) {
            read_row(row, previous);
            pixels.insert(pixels.end(), row.begin() + 1, row.end());
            std::swap(row, previous);
        }

        finish_image();
        return pixels;
    }

    // png_read_end: every chunk after the image data, up to IEND.
    void read_end() {
        // The last IDAT's CRC, read even when the stream ended with bytes of
        // the chunk left: four of them are then taken for the CRC.
        crc_finish(0);

        while (!have_iend_) {
            const std::uint32_t length = read_chunk_header();

            if (chunk_ == IHDR_CHUNK) {
                handle_ihdr(length);
            } else if (chunk_ == IEND_CHUNK) {
                handle_iend(length);
            } else if (chunk_ == IDAT_CHUNK) {
                // An empty IDAT may follow the image. libpng also refuses one
                // after another chunk, by a flag only png_read_info sets, which
                // never sees an IDAT after another chunk.
                if (length > 0) {
                    error("Too many IDATs found");  // png_benign_error: an error in this build
                }

                crc_finish(0);
            } else if (chunk_ == PLTE_CHUNK) {
                handle_plte(length);
            } else if (chunk_ == TRNS_CHUNK) {
                handle_trns(length);
            } else {
                handle_unknown(length);
            }
        }
    }

private:
    // png_default_read_data: a short fread is an error.
    std::span<const std::uint8_t> read(std::size_t count) {
        if (count > input_.size() - position_) {
            error("Read Error");
        }

        const auto bytes = input_.subspan(position_, count);
        position_ += count;
        return bytes;
    }

    [[noreturn]] static void error(const std::string& message) { throw PngAbort{message}; }

    // png_error with zlib's message, or libpng's own text when zlib left none.
    [[noreturn]] void zlib_error(std::string_view fallback) const {
        error(stream_.msg != nullptr ? std::string(stream_.msg) : std::string(fallback));
    }

    [[noreturn]] void chunk_error(std::string_view message) const { error(chunk_message(chunk_, message)); }

    void warning(std::string message) { warnings_.push_back(std::move(message)); }

    void chunk_warning(std::string_view message) { warning(chunk_message(chunk_, message)); }

    // png_read_chunk_header
    std::uint32_t read_chunk_header() {
        const auto head = read(8);
        const std::uint32_t length = big_endian_u32(head.first(4));
        if (length > UINT31_MAX) {
            error("PNG unsigned integer out of range");
        }

        std::ranges::copy(head.subspan(4, 4), chunk_.begin());
        crc_ = update_crc(0, chunk_);

        // png_check_chunk_name: letters only; WA.exe added "w2lv".
        if (!std::ranges::all_of(chunk_, is_letter) && chunk_ != W2LV_CHUNK) {
            chunk_error("invalid chunk type");
        }

        return length;
    }

    std::span<const std::uint8_t> crc_read(std::size_t count) {
        const auto bytes = read(count);
        crc_ = update_crc(crc_, bytes);
        return bytes;
    }

    // png_crc_finish: skips the rest of the chunk and checks its CRC. True
    // when an ancillary chunk's CRC was wrong (a warning).
    bool crc_finish(std::size_t skip) {
        crc_read(skip);

        if (big_endian_u32(read(4)) == crc_) {
            return false;
        }

        if ((chunk_[0] & ANCILLARY_BIT) == 0) {
            chunk_error("CRC error");
        }

        chunk_warning("CRC error");
        return true;
    }

    // png_handle_IHDR
    void handle_ihdr(std::uint32_t length) {
        if (have_ihdr_) {
            error("Out of place IHDR");
        }

        if (length != IHDR_BYTES) {
            error("Invalid IHDR chunk");
        }

        have_ihdr_ = true;
        const auto bytes = crc_read(IHDR_BYTES);
        crc_finish(0);
        info_.width = big_endian_u32(bytes.subspan(0, 4));

        if (info_.width > UINT31_MAX) {
            error("PNG unsigned integer out of range");
        }

        info_.height = big_endian_u32(bytes.subspan(4, 4));

        if (info_.height > UINT31_MAX) {
            error("PNG unsigned integer out of range");
        }

        info_.bit_depth = bytes[8];
        info_.colour_type = bytes[9];
        info_.compression = bytes[10];
        info_.filter = bytes[11];
        info_.interlace = bytes[12];
        check_ihdr();
    }

    // png_check_IHDR: a warning per problem, then one error. Its "Invalid
    // image width/height" tests are for values png_get_uint_31 has already
    // refused.
    void check_ihdr() {
        bool invalid = false;
        const auto problem = [this, &invalid](std::string_view text) {
            warning(std::string(text));
            invalid = true;
        };
        const std::uint32_t width = info_.width;
        const std::uint32_t height = info_.height;
        const std::uint8_t depth = info_.bit_depth;
        const std::uint8_t type = info_.colour_type;
        if (width == 0) {
            problem("Image width is zero in IHDR");
        }

        if (((width + 7) & ~std::uint32_t{7}) > ARCHITECTURE_WIDTH_LIMIT) {
            problem("Image width is too large for this architecture");
        }

        if (width > USER_SIZE_LIMIT) {
            problem("Image width exceeds user limit in IHDR");
        }

        if (height == 0) {
            problem("Image height is zero in IHDR");
        }

        if (height > USER_SIZE_LIMIT) {
            problem("Image height exceeds user limit in IHDR");
        }

        if (depth != 1 && depth != 2 && depth != 4 && depth != 8 && depth != 16) {
            problem("Invalid bit depth in IHDR");
        }

        if (type == 1 || type == 5 || type > std::to_underlying(PngColourType::RGB_ALPHA)) {
            problem("Invalid color type in IHDR");
        }

        const bool needs_eight_bits =
            is(type, PngColourType::RGB) || is(type, PngColourType::GREY_ALPHA) || is(type, PngColourType::RGB_ALPHA);
        if ((is(type, PngColourType::PALETTE) && depth > 8) || (needs_eight_bits && depth < 8)) {
            problem("Invalid color type/bit depth combination in IHDR");
        }

        if (info_.interlace >= 2) {
            problem("Unknown interlace method in IHDR");
        }

        if (info_.compression != 0) {
            problem("Unknown compression method in IHDR");
        }

        if (info_.filter != 0) {
            problem("Unknown filter method in IHDR");
        }

        if (invalid) {
            error("Invalid IHDR data");
        }
    }

    // png_handle_PLTE
    void handle_plte(std::uint32_t length) {
        if (!have_ihdr_) {
            error("Missing IHDR before PLTE");
        }

        if (have_idat_) {
            warning("Invalid PLTE after IDAT");
            crc_finish(length);
            return;
        }

        if (have_plte_) {
            error("Duplicate PLTE chunk");
        }

        have_plte_ = true;

        if ((info_.colour_type & COLOUR_TYPE_COLOUR_BIT) == 0) {
            warning("Ignoring PLTE chunk in grayscale PNG");
            crc_finish(length);
            return;
        }

        if (length > MAX_PALETTE_BYTES || length % 3 != 0) {
            if (is(info_.colour_type, PngColourType::PALETTE)) {
                error("Invalid palette chunk");
            }

            warning("Invalid palette chunk");
            crc_finish(length);
            return;
        }

        // A palette longer than the bit depth allows is cut, silently.
        const std::uint32_t limit =
            is(info_.colour_type, PngColourType::PALETTE) ? std::uint32_t{1} << info_.bit_depth : MAX_PALETTE_ENTRIES;
        const std::uint32_t count = std::min(length / 3, limit);
        const auto bytes = crc_read(std::size_t{3} * count);
        crc_finish(length - 3 * count);
        std::vector<Rgb> palette(count);

        for (std::size_t index = 0; index < count; ++index) {
            palette[index] = Rgb{.red = bytes[3 * index], .green = bytes[3 * index + 1], .blue = bytes[3 * index + 2]};
        }

        info_.palette = std::move(palette);
        // libpng then shortens a tRNS longer than the palette; none can be
        // there yet, since a tRNS before PLTE is always refused.
    }

    // png_handle_tRNS
    void handle_trns(std::uint32_t length) {
        if (!have_ihdr_) {
            error("Missing IHDR before tRNS");
        }

        if (have_idat_) {
            warning("Invalid tRNS after IDAT");
            crc_finish(length);
            return;
        }

        if (info_.has_trns) {
            warning("Duplicate tRNS chunk");
            crc_finish(length);
            return;
        }

        const auto skip = [this, length](std::string message) {
            warning(std::move(message));
            crc_finish(length);
        };
        std::vector<std::uint8_t> alpha;
        std::uint32_t count = 1;
        const std::uint8_t type = info_.colour_type;
        if (is(type, PngColourType::GREY) || is(type, PngColourType::RGB)) {
            // One grey value or one RGB triple, 16 bits each.
            if (length != (is(type, PngColourType::GREY) ? 2U : 6U)) {
                skip("Incorrect tRNS chunk length");
                return;
            }

            crc_read(length);
        } else if (is(type, PngColourType::PALETTE)) {
            if (!have_plte_) {
                warning("Missing PLTE before tRNS");
            }

            // libpng also refuses a length over 256, which a palette of at
            // most 0x300 / 3 entries has refused already.
            const std::size_t palette_size = info_.palette ? info_.palette->size() : 0;
            if (length > palette_size) {
                skip("Incorrect tRNS chunk length");
                return;
            }

            if (length == 0) {
                skip("Zero length tRNS chunk");
                return;
            }

            const auto bytes = crc_read(length);
            alpha.assign(bytes.begin(), bytes.end());
            count = length;
        } else {
            skip("tRNS chunk not allowed with alpha channel");
            return;
        }

        // A tRNS with a bad CRC is dropped.
        if (crc_finish(0)) {
            return;
        }

        info_.has_trns = true;
        info_.trns_alpha = std::move(alpha);
        info_.num_trans = count;
    }

    // png_handle_IEND
    void handle_iend(std::uint32_t length) {
        if (!have_ihdr_ || !have_idat_) {
            error("No image in file");
        }

        have_iend_ = true;

        if (length != 0) {
            warning("Incorrect IEND chunk length");
        }

        crc_finish(length);
    }

    // png_handle_unknown with a user chunk callback: the chunk is read and
    // handed to the callback before its CRC is checked, so a map chunk with
    // a bad CRC is still taken. The game's callback never returns the
    // negative value libpng reports as "error in user chunk".
    void handle_unknown(std::uint32_t length) {
        if (chunk_cache_ == 1) {
            crc_finish(length);
            return;
        }

        if (--chunk_cache_ == 1) {
            warning("No space in chunk cache for unknown chunk");
            crc_finish(length);
            return;
        }

        const auto data = crc_read(length);
        if (!map_chunk_.take(chunk_, data) && (chunk_[0] & ANCILLARY_BIT) == 0) {
            chunk_error("unknown critical chunk");
        }

        crc_finish(0);
    }

    // The refill at the top of png_read_row's loop: the next IDAT when this
    // one is used up, then up to a compression buffer of it.
    void refill() {
        while (idat_remaining_ == 0) {
            crc_finish(0);
            idat_remaining_ = read_chunk_header();

            if (chunk_ != IDAT_CHUNK) {
                error("Not enough image data");
            }
        }

        const std::uint32_t count = std::min(COMPRESSION_BUFFER_BYTES, idat_remaining_);
        std::ranges::copy(crc_read(count), compression_buffer_.begin());
        stream_.next_in = compression_buffer_.data();
        stream_.avail_in = count;
        idat_remaining_ -= count;
    }

    // png_read_row without transforms: inflate one filter byte and one row,
    // then undo the filter.
    void read_row(std::span<std::uint8_t> row, std::span<const std::uint8_t> previous) {
        stream_.next_out = row.data();
        stream_.avail_out = static_cast<uInt>(row.size());

        for (;;) {
            if (stream_.avail_in == 0) {
                refill();
            }

            const int result = inflate(&stream_, Z_PARTIAL_FLUSH);
            if (result == Z_STREAM_END) {
                // png_benign_error, an error in this build: the stream ended
                // inside the row, or before the end of its chunks.
                if (stream_.avail_out != 0 || stream_.avail_in != 0 || idat_remaining_ != 0) {
                    error("Extra compressed data");
                }

                zlib_finished_ = true;
                break;
            }

            if (result != Z_OK) {
                zlib_error("Decompression error");
            }

            if (stream_.avail_out == 0) {
                break;
            }
        }

        unfilter(row[0], row.subspan(1), previous.subspan(1));
    }

    // png_read_filter_row for one byte per pixel.
    void unfilter(std::uint8_t filter, std::span<std::uint8_t> row, std::span<const std::uint8_t> previous) {
        const auto add = [](std::uint8_t value, int predictor) { return static_cast<std::uint8_t>(value + predictor); };

        switch (filter) {
        case std::to_underlying(PngFilter::NONE):
            return;
        case std::to_underlying(PngFilter::SUB):
            for (std::size_t x = 1; x < row.size(); ++x) {
                row[x] = add(row[x], row[x - 1]);
            }

            return;
        case std::to_underlying(PngFilter::UP):
            for (std::size_t x = 0; x < row.size(); ++x) {
                row[x] = add(row[x], previous[x]);
            }

            return;
        case std::to_underlying(PngFilter::AVERAGE):
            for (std::size_t x = 0; x < row.size(); ++x) {
                const int left = x > 0 ? row[x - 1] : 0;
                row[x] = add(row[x], (left + previous[x]) / 2);
            }

            return;
        case std::to_underlying(PngFilter::PAETH):
            for (std::size_t x = 0; x < row.size(); ++x) {
                const int left = x > 0 ? row[x - 1] : 0;
                const int up_left = x > 0 ? previous[x - 1] : 0;
                row[x] = add(row[x], paeth_predictor(left, previous[x], up_left));
            }

            return;
        default:
            // libpng sets the row's first pixel to 0 and keeps the rest unfiltered.
            warning("Ignoring bad adaptive filter type");
            row[0] = 0;
            return;
        }
    }

    // png_read_finish_row past the last row: one more byte is asked of the
    // stream, to see it end.
    void finish_image() {
        if (!zlib_finished_) {
            std::uint8_t extra = 0;
            stream_.next_out = &extra;
            stream_.avail_out = 1;

            for (;;) {
                if (stream_.avail_in == 0) {
                    refill();
                }

                const int result = inflate(&stream_, Z_PARTIAL_FLUSH);
                if (result == Z_STREAM_END) {
                    if (stream_.avail_out == 0 || stream_.avail_in != 0 || idat_remaining_ != 0) {
                        warning("Extra compressed data");
                    }

                    break;
                }

                if (result != Z_OK) {
                    zlib_error("Decompression Error");  // the capital E is png_read_finish_row's
                }

                if (stream_.avail_out == 0) {
                    warning("Extra compressed data");
                    break;
                }
            }

            zlib_finished_ = true;
            stream_.next_out = nullptr;
            stream_.avail_out = 0;
        }

        if (idat_remaining_ != 0 || stream_.avail_in != 0) {
            warning("Extra compression data");
        }

        inflateReset(&stream_);
    }

    std::span<const std::uint8_t> input_;
    std::size_t position_ = 0;
    MapChunkSlot& map_chunk_;
    std::vector<std::string>& warnings_;
    ChunkName chunk_{};
    std::uint32_t crc_ = 0;
    std::uint32_t chunk_cache_ = CHUNK_CACHE_START;
    bool have_ihdr_ = false;
    bool have_plte_ = false;
    bool have_idat_ = false;
    bool have_iend_ = false;
    PngInfo info_;
    z_stream stream_{};
    std::vector<std::uint8_t> compression_buffer_;
    std::uint32_t idat_remaining_ = 0;
    bool zlib_finished_ = false;
};

// MSVC's rand(), whose state the editor's default header draws from.
std::uint32_t next_rand(std::uint32_t& state) {
    state = state * RAND_MULTIPLIER + RAND_INCREMENT;
    return (state >> 16) & RAND_VALUE_MASK;
}

// The editor's header for a picture without a map chunk.
void write_imported_header(MapChunkSlot& map_chunk, std::uint32_t& rand_state) {
    MapHeader header;
    const std::uint32_t seed_high = next_rand(rand_state);
    header.seed = ((seed_high << 15) + next_rand(rand_state)) | 1;
    const std::uint32_t object_high = next_rand(rand_state);
    header.object_seed = (object_high << 15) + next_rand(rand_state);
    header.variant = IMPORTED_VARIANT;
    header.no_indestructible_border = 1;
    header.terrain_word = IMPORTED_TERRAIN_WORD;
    std::ranges::copy(write_map_header(header), map_chunk.buffer.begin());
    map_chunk.set_spawn_quota(0);
}

// How the editor recolours a picture: which entry becomes transparent.
struct EditorTransparency {
    std::uint8_t index = 0;
    std::optional<std::uint8_t> black{};  // a black entry other than the transparent one
    bool several = false;                 // more than one tRNS entry is transparent
};

// The game's checks between png_read_info and png_read_image.
class MapPngCheck {
public:
    MapPngCheck(const PngInfo& info, MapChunkSlot& map_chunk, const MapPngOptions& options, MapPicture& picture)
        : info_(info)
        , map_chunk_(map_chunk)
        , options_(options)
        , picture_(picture) {}

    std::optional<MapPngError> run() {
        const bool editor = options_.mode == MapReadMode::EDITOR;
        if (editor) {
            if (const auto failure = check_alpha()) {
                return failure;
            }
        }

        if (map_chunk_.found) {
            if (!editor && map_chunk_.overflow) {
                return MapPngError::MAP_CHUNK_OVERFLOW;
            }
        } else if (!editor) {
            return MapPngError::MISSING_MAP_CHUNK;
        } else {
            write_imported_header(map_chunk_, picture_.rand_state);
        }

        // WA.exe also wants filter method 0, which png_check_IHDR has made
        // the only one there can be.
        if (info_.bit_depth != 8 || !is(info_.colour_type, PngColourType::PALETTE) || info_.interlace != 0) {
            return MapPngError::NOT_8BIT_PALETTE;
        }

        if (const auto failure = check_size()) {
            return failure;
        }

        // A palette picture has one by now: png_read_info refuses IDAT before PLTE.
        const std::span<const Rgb> palette = info_.palette.value();
        std::ranges::copy(palette, picture_.palette.begin());
        picture_.width = info_.width;
        picture_.height = info_.height;

        if (!editor) {
            if (picture_.palette[0] != Rgb{}) {
                return MapPngError::FIRST_COLOUR_NOT_BLACK;
            }

            if (palette.size() > MATCH_MAX_COLOURS) {
                return MapPngError::TOO_MANY_COLOURS;
            }

            picture_.palette_count = static_cast<std::uint16_t>(palette.size());
            return std::nullopt;
        }

        return choose_transparency(palette);
    }

    [[nodiscard]] const EditorTransparency& transparency() const { return transparency_; }

private:
    // Alpha 0 or 255 only.
    [[nodiscard]] std::optional<MapPngError> check_alpha() const {
        if (!info_.has_trns) {
            return std::nullopt;
        }

        // The game crashes on such a file.
        if (!is(info_.colour_type, PngColourType::PALETTE)) {
            return MapPngError::TRNS_WITHOUT_PALETTE;
        }

        if (!std::ranges::all_of(info_.trns_alpha,
                                 [](std::uint8_t alpha) { return alpha == 0 || alpha == OPAQUE_ALPHA; })) {
            return MapPngError::PARTIAL_TRANSPARENCY;
        }

        return std::nullopt;
    }

    // The size rules and the editor's large-map question.
    std::optional<MapPngError> check_size() {
        const std::uint32_t width = info_.width;
        const std::uint32_t height = info_.height;
        // The editor makes a picture too big for an island a cavern.
        if (options_.mode == MapReadMode::EDITOR && (width >= ISLAND_WIDTH_LIMIT || height >= ISLAND_HEIGHT_LIMIT)) {
            map_chunk_.set_cavern();
        }
        if (const auto error = map_size_error(width, height, map_chunk_.header().cavern != 0)) {
            return error;
        }

        // The area, read unsigned, above the threshold; the sizes keep it
        // under 2^30.
        const std::uint64_t area = std::uint64_t{width} * height;
        if (options_.mode == MapReadMode::EDITOR && options_.large_map_area && area > *options_.large_map_area) {
            picture_.asked_large_map = true;

            if (!options_.accept_large_map) {
                return MapPngError::LARGE_MAP_DECLINED;
            }
        }

        return std::nullopt;
    }

    // The editor's transparent entry: the first tRNS entry with alpha 0,
    // else the first black entry, else a new entry after the palette.
    std::optional<MapPngError> choose_transparency(std::span<const Rgb> palette) {
        const auto& alpha = info_.trns_alpha;
        const auto first_clear = std::ranges::find(alpha, std::uint8_t{0});
        // find_if, not find: the MSVC STL tries to vectorise a find over 3-byte values.
        const auto black = std::ranges::find_if(palette, [](const Rgb& colour) { return colour == Rgb{}; });

        if (first_clear != alpha.end()) {
            transparency_.index = static_cast<std::uint8_t>(first_clear - alpha.begin());
            transparency_.several = std::ranges::find(first_clear + 1, alpha.end(), std::uint8_t{0}) != alpha.end();

            if (black != palette.end()) {
                transparency_.black = static_cast<std::uint8_t>(black - palette.begin());
            }
        } else if (black != palette.end()) {
            transparency_.index = static_cast<std::uint8_t>(black - palette.begin());
        } else if (palette.size() > EDITOR_MAX_COLOURS_WITHOUT_ALPHA) {
            return MapPngError::TOO_MANY_COLOURS_WITHOUT_TRANSPARENCY;
        } else {
            transparency_.index = static_cast<std::uint8_t>(palette.size());
        }

        return std::nullopt;
    }

    const PngInfo& info_;
    MapChunkSlot& map_chunk_;
    const MapPngOptions& options_;
    MapPicture& picture_;
    EditorTransparency transparency_;
};

// After png_read_end, editor only: every transparent entry becomes the
// first, the transparent entry is swapped with entry 0 and entry 0 made
// black.
void recolour_for_editor(MapPicture& picture, const EditorTransparency& transparency,
                         std::span<const std::uint8_t> trns_alpha, bool use_black_as_transparent) {
    auto& pixels = picture.pixels;
    std::uint8_t transparent = transparency.index;

    if (transparency.several) {
        for (std::uint8_t& pixel : pixels) {
            if (pixel < trns_alpha.size() && trns_alpha[pixel] == 0) {
                pixel = transparent;
            }
        }
    }

    // The tRNS entry is unused but black is: ask whether black is meant.
    // libc++ 23's std::ranges::find misses bytes from 0x80 up at -O2, so bytes are compared explicitly.
    const auto uses = [&pixels](std::uint8_t index) {
        return std::ranges::any_of(pixels, [index](std::uint8_t pixel) { return pixel == index; });
    };

    if (transparency.black && !uses(transparent) && uses(*transparency.black)) {
        picture.asked_transparency = true;

        if (use_black_as_transparent) {
            transparent = *transparency.black;
        }
    }

    picture.transparent_index = transparent;
    picture.palette[transparent] = picture.palette[0];
    picture.palette[0] = Rgb{};
    std::uint16_t count = 0;

    for (std::uint8_t& pixel : pixels) {
        if (pixel == 0) {
            pixel = transparent;
        } else if (pixel == transparent) {
            pixel = 0;
        }

        count = std::max<std::uint16_t>(count, static_cast<std::uint16_t>(pixel + 1));
    }

    picture.palette_count = count;
}

MapPngFailure make_failure(MapPngError error, std::vector<std::string> warnings) {
    return MapPngFailure{.error = error, .warnings = std::move(warnings)};
}

}  // namespace

std::optional<MapPngError> map_size_error(std::uint32_t width, std::uint32_t height, bool cavern) {
    if (width < MIN_WIDTH || height < MIN_HEIGHT) {
        return MapPngError::SIZE_TOO_SMALL;
    }

    if (width >= CAVERN_WIDTH_LIMIT || height >= CAVERN_HEIGHT_LIMIT) {
        return MapPngError::SIZE_TOO_BIG;
    }

    if (!cavern && (width >= ISLAND_WIDTH_LIMIT || height >= ISLAND_HEIGHT_LIMIT)) {
        return MapPngError::ISLAND_TOO_BIG;
    }

    if (width % SIZE_STEP != 0 || height % SIZE_STEP != 0) {
        return MapPngError::SIZE_NOT_MULTIPLE_OF_8;
    }

    return std::nullopt;
}

std::optional<std::int32_t> original_result(const MapPngFailure& failure, MapReadMode mode) {
    switch (failure.error) {
    case MapPngError::NOT_A_PNG:
        return 2;
    case MapPngError::PNG_ERROR:
        // The editor shows the text and returns -1.
        return mode == MapReadMode::EDITOR ? -1 : 1;
    case MapPngError::MISSING_MAP_CHUNK:
    case MapPngError::MAP_CHUNK_OVERFLOW:
    case MapPngError::PARTIAL_TRANSPARENCY:
    case MapPngError::NOT_8BIT_PALETTE:
    case MapPngError::FIRST_COLOUR_NOT_BLACK:
    case MapPngError::TOO_MANY_COLOURS:
        return 1;
    case MapPngError::TOO_MANY_COLOURS_WITHOUT_TRANSPARENCY:
        return 5;
    case MapPngError::SIZE_TOO_SMALL:
        return 6;
    case MapPngError::SIZE_TOO_BIG:
        return 7;
    case MapPngError::ISLAND_TOO_BIG:
        return 8;
    case MapPngError::SIZE_NOT_MULTIPLE_OF_8:
        return 9;
    case MapPngError::LARGE_MAP_DECLINED:
        return 10;
    default:  // MapPngError::TRNS_WITHOUT_PALETTE, MapPngError::TOO_LARGE
        return std::nullopt;
    }
}

std::expected<MapPicture, MapPngFailure> read_map_png(std::span<const std::uint8_t> file,
                                                      const MapPngOptions& options) {
    // The game reports a file under 8 bytes as not a PNG too.
    if (file.size() < PNG_SIGNATURE.size() || !std::ranges::equal(file.first(PNG_SIGNATURE.size()), PNG_SIGNATURE)) {
        return std::unexpected(make_failure(MapPngError::NOT_A_PNG, {}));
    }

    MapChunkSlot map_chunk;
    std::vector<std::string> warnings;
    MapPicture picture;
    picture.rand_state = options.rand_state;

    try {
        PngReader png(file.subspan(PNG_SIGNATURE.size()), map_chunk, warnings);
        png.read_info();
        MapPngCheck check(png.info(), map_chunk, options, picture);
        if (const auto error = check.run()) {
            return std::unexpected(make_failure(*error, std::move(warnings)));
        }

        if (std::uint64_t{picture.width} * picture.height > options.max_pixels) {
            return std::unexpected(make_failure(MapPngError::TOO_LARGE, std::move(warnings)));
        }

        picture.pixels = png.read_image();
        png.read_end();
        // A map chunk after the image data reaches the editor here, over its defaults.
        picture.header = map_chunk.header();

        if (map_chunk.found) {
            picture.chunk = map_chunk.name;
            picture.chunk_size = map_chunk.size;
        }

        if (options.mode == MapReadMode::EDITOR) {
            recolour_for_editor(picture, check.transparency(), png.info().trns_alpha, options.use_black_as_transparent);
        }
    } catch (PngAbort& stopped) {
        return std::unexpected(MapPngFailure{
            .error = MapPngError::PNG_ERROR, .png_message = stopped.what(), .warnings = std::move(warnings)});
    }

    picture.warnings = std::move(warnings);
    return picture;
}

}  // namespace wh::assets
