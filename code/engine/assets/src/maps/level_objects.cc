// SPDX-License-Identifier: GPL-3.0-or-later
// Theme objects: index.txt and <name>.inf through the record stream's
// one-byte reads (separators, unsigned numbers and tokens), the index
// loop, an object's load and its cell grids.
#include <wh/assets/maps/level_objects.hh>

#include <algorithm>
#include <bit>
#include <limits>
#include <ranges>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::array<std::uint8_t, 4> SEPARATORS{' ', '\t', '\r', '\n'};
constexpr std::uint8_t INDEX_END_MARKER = '!';
constexpr std::int32_t FULL_CELL_PIXELS = LEVEL_OBJECT_CELL_PIXELS * LEVEL_OBJECT_CELL_PIXELS;
constexpr std::int32_t SOLID_BAND_DIVISOR = 16;
constexpr std::int32_t FREE_BAND_DIVISOR = 8;
constexpr std::uint32_t DECIMAL_BASE = 10;

bool is_separator(std::int32_t character) { return std::ranges::find(SEPARATORS, character) != SEPARATORS.end(); }

// The record stream as the game reads it here: one byte per read, the end
// of the record read as 0xFF, and every byte sign-extended, so a byte of
// 0x80 or more looks like the end too -- but it is consumed.
class TokenStream {
public:
    explicit TokenStream(std::span<const std::uint8_t> record) : record_(record) {}

    [[nodiscard]] std::size_t position() const { return position_; }

    // Stops before the first byte that is not a separator; an end byte is
    // consumed.
    void skip_separators() {
        while (true) {
            const std::size_t at = position_;
            const std::int32_t character = read();
            if (character < 0) {
                return;
            }

            if (!is_separator(character)) {
                position_ = at;
                return;
            }
        }
    }

    // Decimal digits only, wrapping modulo 2^32. Another byte ends the
    // number and stays; `stopped_at` keeps the first such byte that is not
    // a separator.
    std::uint32_t read_unsigned(std::optional<std::size_t>& stopped_at) {
        std::uint32_t value = 0;
        skip_separators();

        while (true) {
            const std::size_t at = position_;
            const std::int32_t character = read();
            if (character < 0) {
                return value;
            }

            if (character >= '0' && character <= '9') {
                value = value * DECIMAL_BASE + static_cast<std::uint32_t>(character - '0');
                continue;
            }

            position_ = at;

            if (!is_separator(character) && !stopped_at) {
                stopped_at = at;
            }

            return value;
        }
    }

    // Up to 31 bytes; a separator ends it and stays, an end byte ends it and
    // is consumed.
    std::string read_token() {
        std::string token;
        skip_separators();

        while (token.size() < MAX_LEVEL_OBJECT_NAME) {
            const std::size_t at = position_;
            const std::int32_t character = read();
            if (character < 0) {
                break;
            }

            if (is_separator(character)) {
                position_ = at;
                break;
            }

            token.push_back(static_cast<char>(character));
        }

        return token;
    }

    // The byte at the position as the helpers would see it, without reading it.
    [[nodiscard]] std::int32_t peek() const {
        return position_ < record_.size() ? std::int32_t{std::bit_cast<std::int8_t>(record_[position_])} : -1;
    }

private:
    std::int32_t read() {
        if (position_ >= record_.size()) {
            return -1;
        }

        return std::bit_cast<std::int8_t>(record_[position_++]);
    }

    std::span<const std::uint8_t> record_;
    std::size_t position_ = 0;
};

// read_level_index has already stopped at an empty token.
bool is_end_marker(const std::string& token) {
    return static_cast<std::uint8_t>(token[0]) == INDEX_END_MARKER && (token.size() == 1 || token[1] == '\0');
}

CoverageCell coverage_of(const Image& picture, std::int32_t cell_x, std::int32_t cell_y) {
    std::int32_t inked = 0;

    for (std::int32_t y = 0; y < LEVEL_OBJECT_CELL_PIXELS; ++y) {
        for (std::int32_t x = 0; x < LEVEL_OBJECT_CELL_PIXELS; ++x) {
            if (picture.pixel(cell_x * LEVEL_OBJECT_CELL_PIXELS + x, cell_y * LEVEL_OBJECT_CELL_PIXELS + y) != 0) {
                ++inked;
            }
        }
    }

    if (inked == FULL_CELL_PIXELS) {
        return CoverageCell::FULL;
    }

    return inked > 0 ? CoverageCell::PARTIAL : CoverageCell::EMPTY;
}

// The fit mask: '0' under the ink, '1' elsewhere; then, from the anchor side
// inwards, (span + depth) / 16 layers (at least 1) where ink must rest on
// solid cells, then (span + depth) / 8 layers (at least 1) where anything
// goes. Both stop before the far edge layer.
std::vector<FitCell> fit_mask(const ObjectCells& cells, ObjectAnchor anchor) {
    std::vector<FitCell> fit;
    fit.reserve(cells.coverage.size());
    std::ranges::transform(cells.coverage, std::back_inserter(fit), [](CoverageCell cell) {
        return cell == CoverageCell::EMPTY ? FitCell::ANY : FitCell::MUST_BE_EMPTY;
    });
    const bool vertical = anchor == ObjectAnchor::TOP || anchor == ObjectAnchor::BOTTOM;
    const std::int32_t span = vertical ? cells.wide : cells.high;
    std::int32_t depth = vertical ? cells.high : cells.wide;
    const std::int32_t extent = span + depth;
    // The cell `along` the anchor side, `layer` cells away from the far side.
    const auto index = [&](std::int32_t along, std::int32_t layer) {
        std::int32_t column = along;
        std::int32_t row = along;

        switch (anchor) {
        case ObjectAnchor::LEFT:
            column = cells.wide - layer - 1;
            break;
        case ObjectAnchor::RIGHT:
            column = layer;
            break;
        case ObjectAnchor::TOP:
            row = cells.high - layer - 1;
            break;
        default:  // ObjectAnchor::BOTTOM
            row = layer;
            break;
        }

        return static_cast<std::size_t>(row) * static_cast<std::size_t>(cells.wide) + static_cast<std::size_t>(column);
    };
    --depth;

    for (std::int32_t layer = 0; layer < std::max(extent / SOLID_BAND_DIVISOR, 1) && depth > 0; ++layer, --depth) {
        for (std::int32_t along = 0; along < span; ++along) {
            const std::size_t at = index(along, depth);
            fit[at] = cells.coverage[at] == CoverageCell::EMPTY ? FitCell::ANY : FitCell::MUST_BE_SOLID;
        }
    }

    for (std::int32_t layer = 0; layer < std::max(extent / FREE_BAND_DIVISOR, 1) && depth > 0; ++layer, --depth) {
        for (std::int32_t along = 0; along < span; ++along) {
            fit[index(along, depth)] = FitCell::ANY;
        }
    }

    return fit;
}

LevelObjectsFailure failure(LevelObjectsError error, std::string name = {},
                            std::optional<ImageError> image_error = std::nullopt) {
    return LevelObjectsFailure{error, std::move(name), image_error};
}

}  // namespace

LevelIndex read_level_index(std::span<const std::uint8_t> record) {
    TokenStream stream(record);
    LevelIndex index;
    index.end = LevelIndexEnd::NAME_LIMIT;

    while (index.names.size() < MAX_LEVEL_OBJECT_NAMES) {
        const std::string token = stream.read_token();
        if (token.empty()) {
            index.end = LevelIndexEnd::EMPTY_TOKEN;
            break;
        }

        if (is_end_marker(token)) {
            index.end = LevelIndexEnd::END_MARKER;
            break;
        }

        const std::int32_t next = stream.peek();
        if (token.size() == MAX_LEVEL_OBJECT_NAME && next >= 0 && !is_separator(next)) {
            index.cut_names.push_back(index.names.size());
        }

        index.names.emplace_back(token.substr(0, token.find('\0')));
    }

    index.bytes_read = stream.position();

    if (index.end == LevelIndexEnd::NAME_LIMIT) {
        TokenStream probe = stream;
        index.more_names_ignored = !probe.read_token().empty();
    }

    return index;
}

LevelObjectNumbers read_level_object_numbers(std::span<const std::uint8_t> record) {
    TokenStream stream(record);
    LevelObjectNumbers numbers;
    for (std::uint32_t& value : numbers.values) {
        value = stream.read_unsigned(numbers.stopped_at);
    }

    numbers.bytes_read = stream.position();
    return numbers;
}

std::expected<LevelObjectInfo, LevelObjectInfoError> read_level_object_info(std::span<const std::uint8_t> record) {
    LevelObjectInfo info;
    info.numbers = read_level_object_numbers(record);
    const auto& values = info.numbers.values;
    if (values[5] > std::to_underlying(ObjectAnchor::BOTTOM)) {
        return std::unexpected(LevelObjectInfoError::BAD_ANCHOR);
    }

    info.weight = std::bit_cast<std::int32_t>(values[0]);
    info.drawing = values[1] == 0 ? ObjectDrawing::BEHIND_TERRAIN : ObjectDrawing::OVER_TERRAIN;
    info.stamps_second_mask = values[2] != 0;
    info.stamps_collision_mask = values[3] != 0;
    info.reserves_cells = values[4] != 0;
    info.anchor = static_cast<ObjectAnchor>(values[5]);
    return info;
}

ObjectAnchor mirrored(ObjectAnchor anchor) {
    switch (anchor) {
    case ObjectAnchor::LEFT:
        return ObjectAnchor::RIGHT;
    case ObjectAnchor::RIGHT:
        return ObjectAnchor::LEFT;
    default:
        return anchor;
    }
}

Image mirror_picture(const Image& picture) {
    Image mirrored_picture = picture;

    if (picture.bits_per_pixel != 8) {
        return mirrored_picture;
    }

    for (std::size_t y = 0; y < picture.height; ++y) {
        const auto row = std::span(mirrored_picture.pixels).subspan(y * picture.stride, picture.width);
        std::ranges::reverse(row);
    }

    return mirrored_picture;
}

ObjectCells build_object_cells(const Image& picture, ObjectAnchor anchor) {
    ObjectCells cells;
    cells.wide = (picture.width + LEVEL_OBJECT_CELL_PIXELS - 1) / LEVEL_OBJECT_CELL_PIXELS;
    cells.high = (picture.height + LEVEL_OBJECT_CELL_PIXELS - 1) / LEVEL_OBJECT_CELL_PIXELS;

    for (std::int32_t y = 0; y < cells.high; ++y) {
        for (std::int32_t x = 0; x < cells.wide; ++x) {
            cells.coverage.push_back(coverage_of(picture, x, y));
        }
    }

    cells.fit = fit_mask(cells, anchor);
    return cells;
}

std::expected<std::vector<LevelObject>, LevelObjectsFailure> read_level_objects(const DirArchive& level,
                                                                                PaletteRegistry& registry) {
    const auto index_entry = level.find(LEVEL_INDEX_RECORD);
    if (!index_entry) {
        return std::unexpected(failure(LevelObjectsError::INDEX_MISSING));
    }

    const auto index_record = level.record(*index_entry);
    if (!index_record) {
        return std::unexpected(failure(LevelObjectsError::RECORD_OUTSIDE_FILE, std::string(LEVEL_INDEX_RECORD)));
    }

    std::vector<LevelObject> objects;
    std::uint64_t picture_bytes = 0;

    for (const std::string& name : read_level_index(*index_record).names) {
        const auto info_entry = level.find(name + ".inf");
        if (!info_entry) {
            return std::unexpected(failure(LevelObjectsError::INFO_MISSING, name));
        }

        const auto info_record = level.record(*info_entry);
        if (!info_record) {
            return std::unexpected(failure(LevelObjectsError::RECORD_OUTSIDE_FILE, name));
        }

        const auto info = read_level_object_info(*info_record);

        const auto image_entry = level.find(name + ".img");
        if (!image_entry) {
            return std::unexpected(failure(LevelObjectsError::IMAGE_MISSING, name));
        }

        const auto image_record = level.record(*image_entry);
        if (!image_record) {
            return std::unexpected(failure(LevelObjectsError::RECORD_OUTSIDE_FILE, name));
        }

        auto picture = read_image(*image_record, registry, PixelAlignment::DWORD);
        if (!picture) {
            return std::unexpected(failure(LevelObjectsError::IMAGE_UNREADABLE, name, picture.error()));
        }

        if (picture->image.bits_per_pixel != 8) {
            return std::unexpected(failure(LevelObjectsError::IMAGE_NOT_8_BIT, name));
        }

        if (!info) {
            return std::unexpected(failure(LevelObjectsError::BAD_ANCHOR, name));
        }

        // The picture and its mirrored copy.
        picture_bytes += 2 * std::uint64_t{picture->image.pixels.size()};

        if (picture_bytes > MAX_LEVEL_OBJECT_BYTES) {
            return std::unexpected(failure(LevelObjectsError::TOO_LARGE, name));
        }

        LevelObject drawn{name, false, *info, std::move(picture->image), {}};
        drawn.cells = build_object_cells(drawn.picture, drawn.info.anchor);
        LevelObject flipped{name, true, *info, mirror_picture(drawn.picture), {}};
        flipped.info.anchor = mirrored(info->anchor);
        flipped.cells = build_object_cells(flipped.picture, flipped.info.anchor);
        objects.push_back(std::move(drawn));
        objects.push_back(std::move(flipped));
    }

    return objects;
}

std::expected<void, ObjectPlacementError> check_object_placement(std::span<const LevelObject> objects,
                                                                 std::int32_t map_cells_wide,
                                                                 std::int32_t map_cells_high) {
    if (objects.empty()) {
        return {};
    }

    std::int64_t total = 0;

    for (const LevelObject& object : objects) {
        if (object.info.weight < 0) {
            return std::unexpected(ObjectPlacementError::WEIGHT_TOTAL_OVERFLOW);
        }

        total += object.info.weight;
    }

    if (total > std::numeric_limits<std::int32_t>::max()) {
        return std::unexpected(ObjectPlacementError::WEIGHT_TOTAL_OVERFLOW);
    }

    if (total == 0) {
        return std::unexpected(ObjectPlacementError::NO_WEIGHT);
    }

    const auto spans_map = [&](const LevelObject& object) {
        return object.cells.wide == map_cells_wide || object.cells.high == map_cells_high;
    };

    if (std::ranges::any_of(objects, spans_map)) {
        return std::unexpected(ObjectPlacementError::OBJECT_SPANS_MAP);
    }

    return {};
}

}  // namespace wh::assets
