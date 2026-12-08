// SPDX-License-Identifier: GPL-3.0-or-later
// Front-end fonts: the 13 fonts and their colour ramp, a font built from its
// sheet, the menus' measures, drawing, and widths with tab stops.
#include <wh/assets/text/frontend_font.hh>

#include <algorithm>
#include <utility>

namespace wh::assets {

namespace {

// clang-format off
// The master charset: A-Z a-z 0-9, punctuation, then the code page's
// letters; 0x0A (drawn as a return arrow) is a character too.
constexpr std::array<std::uint8_t, 220> MASTER_CHARSET{
    'A', 'B', 'C', 'D', 'E', 'F', 'G', 'H', 'I', 'J', 'K', 'L', 'M', 'N', 'O', 'P', 'Q', 'R', 'S', 'T', 'U', 'V',
    'W', 'X', 'Y', 'Z',
    'a', 'b', 'c', 'd', 'e', 'f', 'g', 'h', 'i', 'j', 'k', 'l', 'm', 'n', 'o', 'p', 'q', 'r', 's', 't', 'u', 'v',
    'w', 'x', 'y', 'z',
    '0', '1', '2', '3', '4', '5', '6', '7', '8', '9',
    '`', '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '-', '_', '=', '+', '[', '{', ']', '}', ';', ':', '\'',
    '"', '\\', '|', ',', '<', '.', '>', '/', '?',
    0xA3, 0x7E, 0x9F,
    0xC0, 0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8, 0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF,
    0xD0, 0xD1, 0xD2, 0xD3, 0xD4, 0xD5, 0xD6, 0xD7, 0xD8, 0xD9, 0xDA, 0xDB, 0xDC, 0xDD, 0xDE, 0xDF,
    0xE0, 0xE1, 0xE2, 0xE3, 0xE4, 0xE5, 0xE6, 0xE7, 0xE8, 0xE9, 0xEA, 0xEB, 0xEC, 0xED, 0xEE, 0xEF,
    0xF0, 0xF1, 0xF2, 0xF3, 0xF4, 0xF5, 0xF6, 0xF7, 0xF8, 0xF9, 0xFA, 0xFB, 0xFC, 0xFD, 0xFE, 0xFF,
    0xBF, 0xA1,
    0x80, 0x81, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8A, 0x8B, 0x8C, 0x8D, 0x8E, 0x8F,
    0x90, 0x91, 0x92, 0x93, 0x94,
    0x96, 0x97, 0x98, 0x99, 0x9A, 0x9B, 0x9C, 0x9D, 0x9E,
    0xA2, 0xA5, 0xA6, 0xA7, 0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xB0, 0xB1, 0xB2, 0xB3, 0xB4,
    0xB5, 0xB6, 0xB7, 0xB8,
    0x0A,
    0xB9, 0xBA, 0xBB, 0xBC, 0xBD, 0xBE,
};
// clang-format on
static_assert(MASTER_CHARSET.back() == 0xBE && std::ranges::find(MASTER_CHARSET, 0) == MASTER_CHARSET.end());

constexpr std::array<std::uint8_t, 10> DIGIT_CHARSET{'0', '1', '2', '3', '4', '5', '6', '7', '8', '9'};

// "Graphics" + the name. The surface-memory hint (4, or 8 for SmlFont2)
// does not change any pixel and is left out.
constexpr std::array<FrontendFontSpec, FRONTEND_FONT_COUNT> FONTS{{
    {FrontendFont::STD, "Graphics\\StdFont2.bmp", 17, FontCharset::MASTER, 1, true},
    {FrontendFont::MED, "Graphics\\MedFont2.bmp", 25, FontCharset::MASTER, 1, true},
    {FrontendFont::BIG, "Graphics\\BigFont2.bmp", 33, FontCharset::MASTER, 1, true},
    {FrontendFont::SML, "Graphics\\SmlFont2.bmp", 12, FontCharset::MASTER, 1, true},
    {FrontendFont::NUMBERS, "Graphics\\Numbers.bmp", 28, FontCharset::DIGITS, 1, false},
    {FrontendFont::NUMBERS_SECOND, "Graphics\\Numbers.bmp", 28, FontCharset::DIGITS, 1, false},
    {FrontendFont::NUMBERS_PLAIN, "Graphics\\NumbersPlain.bmp", 21, FontCharset::DIGITS, 0, false},
    {FrontendFont::NUMBERS_ON_BLUE, "Graphics\\NumbersOnBlue.bmp", 24, FontCharset::DIGITS, 0, false},
    {FrontendFont::NUM_SMALL, "Graphics\\NumSmall.bmp", 14, FontCharset::DIGITS, 1, false},
    {FrontendFont::NUM_SMALL_PLAIN, "Graphics\\NumSmallPlain.bmp", 11, FontCharset::DIGITS, 0, false},
    {FrontendFont::NUM_SMALL_ON_BLUE, "Graphics\\NumSmallOnBlue.bmp", 12, FontCharset::DIGITS, 0, false},
    {FrontendFont::NUMBERS_MAP_EDITOR, "Graphics\\NumbersMapEd.bmp", 21, FontCharset::DIGITS, 0, false},
    {FrontendFont::NUMBERS_WEAPON_EDITOR, "Graphics\\NumbersWeapEd.bmp", 23, FontCharset::DIGITS, 0, false},
}};

// clang-format off
// Five falling groups from 252-255, two reordered groups, then nine solid
// colours.
constexpr std::array<std::array<std::uint8_t, FONT_INK_COUNT>, TEXT_COLOUR_COUNT> COLOUR_RAMP{{
    {252, 253, 254, 255}, {248, 249, 250, 251}, {244, 245, 246, 247}, {240, 241, 242, 243}, {236, 237, 238, 239},
    {243, 242, 241, 240}, {250, 249, 248, 218},
    {215, 215, 215, 215}, {214, 214, 214, 214}, {213, 213, 213, 213}, {212, 212, 212, 212}, {211, 211, 211, 211},
    {238, 238, 238, 238}, {237, 237, 237, 237}, {235, 235, 235, 235}, {186, 186, 186, 186},
}};
// clang-format on

constexpr std::array<std::uint8_t, 2> SPACE_CODES{0x20, 0xA0};  // a quarter of the cell
constexpr std::array<std::uint8_t, 2> SKIPPED_CODES{0x0D, 0x0B};
constexpr std::int32_t SPACE_DIVISOR = 4;
constexpr std::uint8_t TAB_CODE = '\t';
constexpr std::int32_t DEFAULT_TAB_ADVANCES = 8;

// libc++ 23's std::ranges::find misses bytes from 0x80 up at -O2, so bytes are compared explicitly.
bool contains(std::span<const std::uint8_t> codes, std::uint8_t code) {
    return std::ranges::any_of(codes, [code](std::uint8_t listed) { return listed == code; });
}

std::string_view up_to_nul(std::string_view text) { return text.substr(0, text.find('\0')); }

struct InkBox {
    std::int32_t top = 0;     // the cell if the band is blank
    std::int32_t bottom = 0;  // last inked row, or -1
    std::int32_t left = 0;
    std::int32_t right = 0;
};

InkBox ink_box(const BmpPicture& sheet, std::int32_t band_top, std::int32_t cell) {
    const auto inked = [&](std::int32_t x, std::int32_t y) {
        return sheet.pixels[static_cast<std::size_t>(band_top + y) * static_cast<std::size_t>(sheet.width) +
                            static_cast<std::size_t>(x)] != 0;
    };
    const auto row_inked = [&](std::int32_t y) {
        for (std::int32_t x = 0; x < sheet.width; ++x) {
            if (inked(x, y)) {
                return true;
            }
        }

        return false;
    };
    const auto column_inked = [&](std::int32_t x) {
        for (std::int32_t y = 0; y < cell; ++y) {
            if (inked(x, y)) {
                return true;
            }
        }

        return false;
    };
    InkBox box{.top = 0, .bottom = -1, .left = 0, .right = -1};
    while (box.top < cell && !row_inked(box.top)) {
        ++box.top;
    }

    for (std::int32_t y = cell - 1; y >= 0; --y) {
        if (row_inked(y)) {
            box.bottom = y;
            break;
        }
    }
    while (box.left < sheet.width && !column_inked(box.left)) {
        ++box.left;
    }

    for (std::int32_t x = sheet.width - 1; x >= 0; --x) {
        if (column_inked(x)) {
            box.right = x;
            break;
        }
    }

    return box;
}

}  // namespace

std::span<const FrontendFontSpec, FRONTEND_FONT_COUNT> frontend_fonts() { return FONTS; }

const FrontendFontSpec& frontend_font(FrontendFont font) { return FONTS[std::to_underlying(font)]; }

std::span<const std::uint8_t> font_charset(FontCharset charset) {
    if (charset == FontCharset::DIGITS) {
        return DIGIT_CHARSET;
    }

    return MASTER_CHARSET;
}

std::expected<GameFont, GameFontFailure> build_game_font(const BmpPicture& sheet, std::int32_t cell_height,
                                                         std::span<const std::uint8_t> charset,
                                                         std::int32_t advance_spacing, bool all_codes) {
    if (sheet.width <= 0) {
        return std::unexpected(GameFontFailure{GameFontError::EMPTY_SHEET, 0});
    }

    if (cell_height <= 0) {
        return std::unexpected(GameFontFailure{GameFontError::BAD_CELL_HEIGHT, 0});
    }

    charset = charset.first(static_cast<std::size_t>(std::ranges::find(charset, 0) - charset.begin()));
    const auto charset_length = static_cast<std::int32_t>(charset.size());

    GameFont font;
    font.cell_height_ = cell_height;
    std::int32_t min_top = cell_height;
    std::int32_t max_bottom = 0;
    std::int32_t count = 0;
    std::int32_t total = 0;

    for (std::size_t code_index = 0; code_index < font.glyphs_.size(); ++code_index) {
        const auto code = static_cast<std::uint8_t>(code_index);
        GameGlyph& glyph = font.glyphs_[code_index];
        if (contains(SPACE_CODES, code)) {
            glyph.advance = cell_height / SPACE_DIVISOR;
            ++count;
            total += glyph.advance;
            continue;
        }

        if (contains(SKIPPED_CODES, code)) {
            continue;
        }

        // A code outside the charset (0 never matches) takes the band after it.
        const auto found = code == 0
                               ? charset.end()
                               : std::ranges::find_if(charset, [code](std::uint8_t listed) { return listed == code; });
        if (found == charset.end() && !all_codes) {
            continue;
        }

        const auto band = static_cast<std::int32_t>(found - charset.begin());
        const std::int32_t band_top = band * cell_height;
        if (band_top + cell_height > sheet.height) {
            continue;
        }

        const InkBox box = ink_box(sheet, band_top, cell_height);
        if (box.top == cell_height) {
            return std::unexpected(GameFontFailure{GameFontError::BLANK_GLYPH, code});
        }

        glyph.present = true;
        glyph.band = static_cast<std::uint16_t>(band);
        glyph.top = box.top;
        glyph.width = box.right + 1 - box.left;
        glyph.height = box.bottom + 1 - box.top;
        glyph.advance = glyph.width + advance_spacing;

        for (std::int32_t y = box.top; y <= box.bottom; ++y) {
            const auto row =
                std::span(sheet.pixels)
                    .subspan(static_cast<std::size_t>(band_top + y) * static_cast<std::size_t>(sheet.width) +
                                 static_cast<std::size_t>(box.left),
                             static_cast<std::size_t>(glyph.width));
            glyph.pixels.insert(glyph.pixels.end(), row.begin(), row.end());
        }

        min_top = std::min(min_top, box.top);
        max_bottom = std::max(max_bottom, box.bottom + 1);
        ++count;
        total += glyph.advance;
    }

    font.average_advance_ = total / count;  // the two spaces make count at least 2
    font.max_glyph_height_ = max_bottom - min_top + 1;

    // By code index, not by the charset's characters.
    for (std::int32_t code = 0; code < charset_length; ++code) {
        font.glyphs_[static_cast<std::size_t>(code)].top -= min_top;
    }

    return font;
}

std::expected<GameFont, GameFontFailure> build_game_font(const BmpPicture& sheet, FrontendFont font) {
    const FrontendFontSpec& spec = frontend_font(font);
    return build_game_font(sheet, spec.cell_height, font_charset(spec.charset), spec.advance_spacing, spec.all_codes);
}

std::int32_t GameFont::width(std::string_view text) const {
    std::int32_t total = 0;

    for (const char character : up_to_nul(text)) {
        total += glyph(static_cast<std::uint8_t>(character)).advance;
    }

    return total;
}

TextSize GameFont::sprite_size(std::string_view text) const {
    return TextSize{std::max(width(text) - 1, 0) + 1, max_glyph_height_ + 1};
}

std::vector<TextGlyph> GameFont::layout(std::string_view text, std::int32_t x, std::int32_t y) const {
    std::vector<TextGlyph> placed;
    std::int32_t pen = x;
    text = up_to_nul(text);

    for (std::size_t index = 0; index < text.size(); ++index) {
        const auto code = static_cast<std::uint8_t>(text[index]);
        const GameGlyph& drawn = glyph(code);
        if (drawn.present) {
            placed.push_back(TextGlyph{index, code, pen, y + drawn.top});
        }

        pen += drawn.advance;
    }

    return placed;
}

std::int32_t GameFont::width_with_tabs(std::string_view text, std::span<const std::int32_t> stops,
                                       std::int32_t x) const {
    std::int32_t pen = x;

    for (const char character : up_to_nul(text)) {
        const auto code = static_cast<std::uint8_t>(character);
        if (code != TAB_CODE) {
            pen += glyph(code).advance;
            continue;
        }

        if (stops.size() > 1) {
            const auto next = std::ranges::find_if(stops, [&](std::int32_t stop) { return stop > pen; });
            pen = next != stops.end() ? *next : stops.back();
            continue;
        }

        std::int32_t stop = stops.empty() ? DEFAULT_TAB_ADVANCES * average_advance_ : stops.front();
        if (stop == 0) {
            stop = 1;
        }

        pen = stop * (pen / stop + 1);
    }

    return pen - x;
}

std::span<const std::array<std::uint8_t, FONT_INK_COUNT>, TEXT_COLOUR_COUNT> text_colour_ramp() { return COLOUR_RAMP; }

std::expected<std::optional<std::array<std::uint8_t, 256>>, TextColourError> text_colour_table(std::uint8_t colour) {
    if (colour >= TEXT_COLOUR_COUNT) {
        return std::unexpected(TextColourError::PAST_RAMP);
    }

    if (colour == 0) {
        return std::nullopt;
    }

    std::array<std::uint8_t, 256> table{};

    for (std::size_t ink = 0; ink < FONT_INK_COUNT; ++ink) {
        table[FONT_INK_FIRST + ink] = COLOUR_RAMP[colour][ink];
    }

    return table;
}

}  // namespace wh::assets
