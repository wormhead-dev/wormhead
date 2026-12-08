// SPDX-License-Identifier: GPL-3.0-or-later
// The in-match fonts: a FNT record, a .fex extension, the clock's built
// glyphs, and measuring and drawing text.
#include <wh/assets/text/font.hh>

#include <byte_stream.hh>

#include <wh/assets/text/language.hh>

#include <algorithm>
#include <cstring>
#include <utility>

namespace wh::assets {

namespace {

constexpr std::size_t SIZE_FIELD_OFFSET = 4;
constexpr std::size_t COLOUR_COUNT_OFFSET = 10;
constexpr std::size_t COLOURS_OFFSET = 12;
constexpr std::size_t CHAR_MAP_SIZE = 256;
constexpr std::size_t GLYPH_ENTRY_SIZE = 12;
constexpr std::size_t MAX_COLOURS = 255;            // WA.exe's index table holds black and 255 colours
constexpr std::uint16_t LARGEST_SIGNED = 0x7FFF;    // what a signed 16-bit read still takes as positive
constexpr std::int16_t EXTRA_ROW_FROM = 16;         // .fex cells get one more row from this cell height
constexpr std::uint8_t SPACE = 0x20;
constexpr std::int32_t SPARE_COLUMNS = 2;           // a forward glyph needs these after it
constexpr std::uint8_t CLOCK_DASH = '-';
constexpr std::uint8_t CLOCK_EIGHT = '8';
constexpr std::uint8_t CLOCK_COLON = ':';
constexpr std::uint8_t CLOCK_DOT = '.';
constexpr std::uint8_t CLOCK_UNLIT_COLON = ';';
constexpr std::size_t CLOCK_SAMPLE_OFFSET = 5;      // the byte of '-' and '8' WA.exe takes the colours from

std::size_t align4(std::size_t offset) { return (offset + 3) & ~std::size_t{3}; }

// The ink box of an extension cell on its raw intensities: the first and
// last row and column of its first cell-height rows holding anything but 0
// (WA.exe's four scans from each side find the same box). `present` is the
// part of the cell the file holds; the rest is 0, so it is not scanned.
std::optional<FontGlyph> ink_box(std::span<const std::uint8_t> present, std::size_t size) {
    const std::size_t scanned = std::min(present.size(), size * size);
    std::size_t left = size;
    std::size_t right = 0;
    std::size_t top = size;
    std::size_t bottom = 0;
    for (std::size_t at = 0; at < scanned; ++at) {
        if (present[at] == 0) {
            continue;
        }

        const std::size_t row = at / size;
        const std::size_t column = at % size;
        left = std::min(left, column);
        right = std::max(column, right);
        top = std::min(top, row);
        bottom = std::max(bottom, row);
    }

    if (left == size) {
        return std::nullopt;
    }

    return FontGlyph{.cell_left = static_cast<std::uint16_t>(left),
                     .top = static_cast<std::uint16_t>(top),
                     .width = static_cast<std::uint16_t>(right - left + 1),
                     .height = static_cast<std::uint16_t>(bottom - top + 1)};
}

}  // namespace

std::expected<Font, FontError> read_font(std::span<const std::uint8_t> record, PaletteRegistry& registry) {
    const auto size_field = u32_at(record, SIZE_FIELD_OFFSET);
    const auto colour_count = u16_at(record, COLOUR_COUNT_OFFSET);
    if (!size_field || !colour_count) {
        return std::unexpected(FontError::TRUNCATED_HEADER);
    }

    if (*colour_count > MAX_COLOURS) {
        return std::unexpected(FontError::TOO_MANY_COLOURS);
    }

    Font font;
    ByteStream stream(record);
    stream.seek(COLOURS_OFFSET);
    const auto triples = stream.take(std::size_t{*colour_count} * 3);
    if (!triples) {
        return std::unexpected(FontError::TRUNCATED_HEADER);
    }

    // Black first, then the colours: file value v + 1 is colour v.
    std::array<std::uint8_t, 256> table{};
    table[0] = registry.index_byte(Rgb{});

    for (std::size_t index = 0; index < *colour_count; ++index) {
        const Rgb colour{(*triples)[3 * index], (*triples)[3 * index + 1], (*triples)[3 * index + 2]};
        font.colours_.push_back(colour);
        table[index + 1] = registry.index_byte(colour);
    }

    const auto char_map = stream.take(CHAR_MAP_SIZE);
    const auto cell_height = stream.u16();
    const auto glyph_count = stream.u16();
    if (!char_map || !cell_height || !glyph_count) {
        return std::unexpected(FontError::TRUNCATED_HEADER);
    }

    if (*cell_height > LARGEST_SIGNED) {
        return std::unexpected(FontError::NEGATIVE_CELL_HEIGHT);
    }

    if (*glyph_count > LARGEST_SIGNED) {
        return std::unexpected(FontError::NEGATIVE_GLYPH_COUNT);
    }

    std::ranges::copy(*char_map, font.char_map_.begin());
    font.cell_height_ = static_cast<std::int16_t>(*cell_height);
    font.space_advance_ = static_cast<std::int16_t>(font.cell_height_ / 5 + 1);

    const std::size_t glyph_table = align4(stream.position());
    stream.seek(glyph_table);

    if (stream.position() != glyph_table) {
        return std::unexpected(FontError::TRUNCATED_GLYPH_TABLE);
    }

    std::vector<std::uint32_t> offsets;

    for (std::size_t index = 0; index < *glyph_count; ++index) {
        const auto cell_left = stream.u16();
        const auto top = stream.u16();
        const auto width = stream.u16();
        const auto height = stream.u16();
        const auto offset = stream.u32();
        if (!cell_left || !top || !width || !height || !offset) {
            return std::unexpected(FontError::TRUNCATED_GLYPH_TABLE);
        }

        font.glyphs_.push_back({.cell_left = *cell_left, .top = *top, .width = *width, .height = *height});
        offsets.push_back(*offset);
    }

    font.pixel_area_ = glyph_table + GLYPH_ENTRY_SIZE * *glyph_count;
    font.record_glyph_count_ = *glyph_count;

    // The remap over (size field - pixel area) / 4 groups, the
    // difference taken as a signed 32-bit number.
    const auto difference = static_cast<std::int64_t>(
        static_cast<std::int32_t>(*size_field - static_cast<std::uint32_t>(font.pixel_area_)));
    const std::int64_t groups = difference / 4;
    if (groups <= 0) {
        return std::unexpected(FontError::NO_PIXEL_GROUPS);
    }

    const std::size_t mapped_end = font.pixel_area_ + 4 * static_cast<std::size_t>(groups);
    if (mapped_end > record.size()) {
        return std::unexpected(FontError::SIZE_FIELD_PAST_RECORD);
    }

    font.record_.assign(record.begin(), record.end());

    for (std::size_t offset = font.pixel_area_; offset < mapped_end; ++offset) {
        std::uint8_t& value = font.record_[offset];
        if (value > *colour_count) {
            return std::unexpected(FontError::PIXEL_ABOVE_COLOUR_COUNT);
        }

        value = table[value];
    }

    if (std::ranges::any_of(font.char_map_, [&](std::uint8_t entry) { return entry > *glyph_count; })) {
        return std::unexpected(FontError::CHARMAP_ENTRY_PAST_GLYPHS);
    }

    for (std::size_t index = 0; index < font.glyphs_.size(); ++index) {
        const FontGlyph& glyph = font.glyphs_[index];
        if (glyph.top + glyph.height > font.cell_height_) {
            return std::unexpected(FontError::GLYPH_BELOW_CELL);
        }

        const std::uint64_t start = std::uint64_t{font.pixel_area_} + offsets[index];
        const std::uint64_t size = std::uint64_t{glyph.width} * glyph.height;
        if (start + size > record.size()) {
            return std::unexpected(FontError::GLYPH_PIXELS_OUTSIDE_RECORD);
        }

        const auto pixels =
            std::span(font.record_).subspan(static_cast<std::size_t>(start), static_cast<std::size_t>(size));
        font.glyph_pixels_.emplace_back(pixels.begin(), pixels.end());
        font.record_offsets_.emplace_back(offsets[index]);
    }

    return font;
}

std::optional<std::size_t> Font::glyph_for(std::uint8_t character) const {
    const std::uint8_t entry = char_map_[character];
    if (entry == 0) {
        return std::nullopt;
    }

    return std::size_t{entry} - 1;
}

GlyphImage Font::glyph_image(std::size_t index) const {
    return {.width = glyphs_[index].width, .height = glyphs_[index].height, .pixels = glyph_pixels_[index]};
}

void Font::add_glyph(const FontGlyph& box, std::vector<std::uint8_t> pixels, std::uint8_t character) {
    glyphs_.push_back(box);
    glyph_pixels_.push_back(std::move(pixels));
    record_offsets_.emplace_back(std::nullopt);
    char_map_[character] = static_cast<std::uint8_t>(glyphs_.size());
}

std::optional<std::int32_t> Font::char_advance(std::uint8_t character) const {
    if (character == SPACE || character == std::to_underlying(LanguageCode::NO_BREAK_SPACE)) {
        return space_advance_;
    }

    const auto glyph = glyph_for(character);
    if (!glyph) {
        return std::nullopt;
    }

    return glyphs_[*glyph].width + 1;
}

std::int32_t Font::max_char_width() const {
    std::int32_t widest = space_advance_;

    for (const FontGlyph& glyph : glyphs_) {
        widest = std::max<std::int32_t>(widest, glyph.width + 1);
    }

    return widest;
}

TextLayout Font::layout(std::string_view text, std::int32_t x, std::int32_t surface_width,
                        TextDirection direction) const {
    text = text.substr(0, text.find('\0'));
    TextLayout layout;

    if (direction == TextDirection::BACKWARD) {
        for (std::size_t byte = text.size(); byte-- > 0;) {
            const auto glyph = glyph_for(static_cast<std::uint8_t>(text[byte]));
            if (!glyph) {
                layout.advance += space_advance_;
                continue;
            }

            const std::int32_t width = glyphs_[*glyph].width;
            if (x - layout.advance - width < 0) {
                layout.stopped_at = static_cast<std::int32_t>(byte);
                return layout;
            }

            layout.glyphs.push_back({.byte = byte, .glyph = *glyph, .x = x - width - layout.advance});
            layout.advance += width + 1;
        }

        layout.stopped_at = -1;
        return layout;
    }

    std::size_t byte = 0;
    for (; byte < text.size(); ++byte) {
        if (layout.advance + x >= surface_width) {
            break;
        }

        const auto glyph = glyph_for(static_cast<std::uint8_t>(text[byte]));
        if (!glyph) {
            layout.advance += space_advance_;
            continue;
        }

        const std::int32_t width = glyphs_[*glyph].width;
        if (width + layout.advance + x + SPARE_COLUMNS > surface_width) {
            break;
        }

        layout.glyphs.push_back({.byte = byte, .glyph = *glyph, .x = x + layout.advance});
        layout.advance += width + 1;
    }

    layout.stopped_at = static_cast<std::int32_t>(byte);
    return layout;
}

// An opaque copy of each glyph's rectangle.
std::expected<TextLayout, DrawError> Font::draw(TextSurface& surface, std::int32_t x, std::int32_t y,
                                                std::string_view text, TextDirection direction) const {
    if (surface.stride < surface.width || surface.height < 0 || surface.width < 0 ||
        surface.pixels.size() < static_cast<std::size_t>(surface.stride) * static_cast<std::size_t>(surface.height)) {
        return std::unexpected(DrawError::SURFACE_TOO_SMALL);
    }

    if (x < 0 || y < 0 || cell_height_ + y > surface.height) {
        return std::unexpected(DrawError::OUTSIDE_SURFACE);
    }

    if (direction == TextDirection::BACKWARD && x > surface.width) {
        return std::unexpected(DrawError::START_PAST_RIGHT_EDGE);
    }

    TextLayout placed = layout(text, x, surface.width, direction);
    for (const GlyphPlacement& placement : placed.glyphs) {
        const FontGlyph& glyph = glyphs_[placement.glyph];
        const std::vector<std::uint8_t>& pixels = glyph_pixels_[placement.glyph];
        for (std::size_t row = 0; row < glyph.height; ++row) {
            const std::size_t line = static_cast<std::size_t>(y) + glyph.top + row;
            const auto source = std::span(pixels).subspan(row * glyph.width, glyph.width);
            std::ranges::copy(source, surface.pixels.begin() +
                                          static_cast<std::ptrdiff_t>(line * static_cast<std::size_t>(surface.stride) +
                                                                      static_cast<std::size_t>(placement.x)));
        }
    }

    return placed;
}

std::expected<FontExtension, FontError> read_font_extension(std::span<const std::uint8_t> file,
                                                            std::int16_t cell_height,
                                                            std::span<const std::uint8_t> charset) {
    FontExtension extension;
    extension.cell_height = cell_height;
    const auto size = static_cast<std::size_t>(std::max<std::int16_t>(cell_height, 0));
    extension.rows_per_cell = cell_height >= EXTRA_ROW_FROM ? size + 1 : size;
    const auto end = std::ranges::find(charset, std::uint8_t{0});
    extension.charset.assign(charset.begin(), end);
    // At most 0x8000 * 0x7FFF bytes a cell; the cells together can pass
    // 2^32, so they are counted in 64 bits.
    const std::size_t cell_bytes = extension.rows_per_cell * size;
    const std::uint64_t cells = extension.charset.size();

    // A cell that starts past the file is all 0, which WA.exe's scan finds
    // blank; the first blank cell is the result either way.
    if (cells > 0 && (cells - 1) * cell_bytes >= file.size()) {
        return std::unexpected(FontError::EXTENSION_BLANK_CELL);
    }

    // Only the bytes the file holds are kept: a short file leaves the rest 0.
    const std::uint64_t wanted = cells * cell_bytes;
    extension.intensities.assign(
        file.begin(), file.begin() + static_cast<std::ptrdiff_t>(std::min<std::uint64_t>(wanted, file.size())));

    for (std::size_t cell = 0; cell < extension.charset.size(); ++cell) {
        const std::size_t start = cell * cell_bytes;
        const auto present =
            std::span(extension.intensities).subspan(start, std::min(cell_bytes, extension.intensities.size() - start));
        const auto box = ink_box(present, size);
        if (!box) {
            return std::unexpected(FontError::EXTENSION_BLANK_CELL);
        }

        extension.glyphs.push_back(*box);
    }

    return extension;
}

std::array<std::uint8_t, 256> extension_ramp(const PaletteRegistry& registry, Rgb colour) {
    std::array<std::uint8_t, 256> ramp{};
    for (unsigned level = 0; level < ramp.size(); ++level) {
        const Rgb shade{static_cast<std::uint8_t>(level * colour.red / 255),
                        static_cast<std::uint8_t>(level * colour.green / 255),
                        static_cast<std::uint8_t>(level * colour.blue / 255)};
        const auto nearest = registry.find_nearest(shade);
        ramp[level] = nearest ? nearest->index : std::uint8_t{0};
    }

    return ramp;
}

std::expected<void, FontError> extend_font(Font& font, const FontExtension& extension,
                                           const std::array<std::uint8_t, 256>& ramp) {
    if (extension.cell_height != font.cell_height_) {
        return std::unexpected(FontError::EXTENSION_CELL_MISMATCH);
    }

    if (font.glyphs_.size() + extension.charset.size() > CHAR_MAP_SIZE - 1) {
        return std::unexpected(FontError::EXTENSION_PAST_CHARMAP);
    }

    const auto size = static_cast<std::size_t>(extension.cell_height);
    const std::size_t cell_bytes = extension.rows_per_cell * size;
    for (std::size_t cell = 0; cell < extension.charset.size(); ++cell) {
        const FontGlyph& box = extension.glyphs[cell];
        std::vector<std::uint8_t> pixels;
        for (std::size_t row = 0; row < box.height; ++row) {
            const std::size_t start = cell * cell_bytes + (box.top + row) * size + box.cell_left;

            for (std::size_t column = 0; column < box.width; ++column) {
                pixels.push_back(ramp[extension.intensity(start + column)]);
            }
        }

        font.add_glyph(box, std::move(pixels), extension.charset[cell]);
    }

    return {};
}

std::expected<void, FontError> add_clock_glyphs(Font& font, std::uint8_t background) {
    const auto record_glyph = [&](std::uint8_t character) -> std::optional<std::size_t> {
        const auto glyph = font.glyph_for(character);
        if (!glyph || !font.record_offsets_[*glyph]) {
            return std::nullopt;
        }

        return glyph;
    };
    const auto dash = record_glyph(CLOCK_DASH);
    const auto eight = record_glyph(CLOCK_EIGHT);
    const auto colon = record_glyph(CLOCK_COLON);
    if (!dash || !eight || !colon) {
        return std::unexpected(FontError::MISSING_CLOCK_GLYPHS);
    }

    const FontGlyph box = font.glyphs_[*colon];
    if (box.width > font.cell_height_) {
        return std::unexpected(FontError::CLOCK_COLON_WIDER_THAN_CELL);
    }

    if (font.glyphs_.size() + 2 > CHAR_MAP_SIZE - 1) {
        return std::unexpected(FontError::EXTENSION_PAST_CHARMAP);
    }

    const auto sample = [&](std::size_t glyph) -> std::optional<std::uint8_t> {
        const std::uint64_t at = std::uint64_t{font.pixel_area_} + *font.record_offsets_[glyph] + CLOCK_SAMPLE_OFFSET;
        if (at >= font.record_.size()) {
            return std::nullopt;
        }

        return font.record_[static_cast<std::size_t>(at)];
    };
    const auto unlit = sample(*dash);
    const auto lit = sample(*eight);
    if (!unlit || !lit) {
        return std::unexpected(FontError::SAMPLE_OUTSIDE_PIXELS);
    }

    // '.': the colon's lower half (from row height / 2) over the background.
    const std::vector<std::uint8_t> colon_pixels = font.glyph_pixels_[*colon];
    std::vector<std::uint8_t> dot(colon_pixels.size(), background);
    const std::size_t half = box.height / 2u;
    std::ranges::copy(std::span(colon_pixels).subspan(half * box.width),
                      dot.begin() + static_cast<std::ptrdiff_t>(half * box.width));
    // ';': the colon with its lit pixels unlit.
    std::vector<std::uint8_t> unlit_colon = colon_pixels;
    std::ranges::replace(unlit_colon, *lit, *unlit);
    font.add_glyph(box, std::move(dot), CLOCK_DOT);
    font.add_glyph(box, std::move(unlit_colon), CLOCK_UNLIT_COLON);
    return {};
}

}  // namespace wh::assets
