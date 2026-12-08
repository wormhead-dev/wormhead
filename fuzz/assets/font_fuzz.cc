// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for wh::assets fonts. The input is a 16-bit length, a
// FNT record of that length and a .fex file. A font that reads has its
// glyphs inside the record, lays out and draws inside its surface, and
// takes the extension and the clock glyphs or names why not.
#include <wh/assets/text/font.hh>
#include <wh/assets/text/hud_fonts.hh>

#include <algorithm>
#include <cstdint>
#include <exception>
#include <span>
#include <string_view>
#include <vector>

namespace assets = wh::assets;

namespace {

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

constexpr std::string_view SAMPLE_TEXT = "AB 8:-.;\xA0\x80z";
constexpr std::int32_t SURFACE_WIDTH = 48;
constexpr assets::Rgb RAMP_COLOUR{250, 200, 100};
constexpr std::uint8_t CLOCK_BACKGROUND = 8;

void check_font(const assets::Font& font) {
    require(font.line_height() >= 0);
    require(font.space_advance() == font.line_height() / 5 + 1);
    require(font.colours().size() <= 255);
    require(font.record_glyph_count() <= font.glyphs().size());

    for (std::size_t character = 0; character < 256; ++character) {
        const auto glyph = font.glyph_for(static_cast<std::uint8_t>(character));
        if (glyph) {
            require(*glyph < font.glyphs().size());
        }
    }

    for (std::size_t index = 0; index < font.glyphs().size(); ++index) {
        const assets::GlyphImage image = font.glyph_image(index);
        require(image.width == font.glyphs()[index].width && image.height == font.glyphs()[index].height);
        require(image.pixels.size() == static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height));
        require(font.glyphs()[index].top + font.glyphs()[index].height <= font.line_height());
    }

    require(font.max_char_width() >= font.space_advance());

    const std::int32_t height = font.line_height() + 1;
    std::vector<std::uint8_t> pixels(static_cast<std::size_t>(SURFACE_WIDTH) * static_cast<std::size_t>(height));
    assets::TextSurface surface{pixels, SURFACE_WIDTH, SURFACE_WIDTH, height};

    for (const auto direction : {assets::TextDirection::FORWARD, assets::TextDirection::BACKWARD}) {
        for (const std::int32_t x : {0, 5, SURFACE_WIDTH - 1, SURFACE_WIDTH}) {
            const assets::TextLayout layout = font.layout(SAMPLE_TEXT, x, SURFACE_WIDTH, direction);
            for (const assets::GlyphPlacement& placement : layout.glyphs) {
                require(placement.byte < SAMPLE_TEXT.size());
                require(placement.glyph < font.glyphs().size());
                require(placement.x >= 0 && placement.x + font.glyphs()[placement.glyph].width <= SURFACE_WIDTH);
            }

            const auto drawn = font.draw(surface, x, 0, SAMPLE_TEXT, direction);
            if (drawn) {
                require(drawn->glyphs.size() == layout.glyphs.size());
            }
        }
    }
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> input(data, size);
    if (input.size() < 2) {
        return 0;
    }

    const std::size_t record_size = std::min(static_cast<std::size_t>(input[0] | (input[1] << 8)), input.size() - 2);
    const auto record = input.subspan(2, record_size);
    const auto extension_file = input.subspan(2 + record_size);

    assets::PaletteRegistry registry(1, 254);
    auto font = assets::read_font(record, registry);
    const std::int16_t cell_height = font ? font->line_height() : static_cast<std::int16_t>(input[0] & 0x1F);
    const auto charset = assets::hud_font_extension_charset();
    const auto extension = assets::read_font_extension(extension_file, cell_height, charset);
    if (extension) {
        require(extension->charset.size() <= charset.size());
        require(extension->glyphs.size() == extension->charset.size());
        // Only the bytes the file holds; never more than the cells take.
        require(extension->intensities.size() <= extension_file.size());
        require(std::uint64_t{extension->intensities.size()} <= std::uint64_t{extension->charset.size()} *
                                                                    extension->rows_per_cell *
                                                                    static_cast<std::uint64_t>(cell_height));
    }

    if (!font) {
        return 0;
    }

    check_font(*font);

    if (extension) {
        const std::size_t before = font->glyphs().size();

        if (assets::extend_font(*font, *extension, assets::extension_ramp(registry, RAMP_COLOUR))) {
            require(font->glyphs().size() == before + extension->glyphs.size());
        }

        check_font(*font);
    }

    if (assets::add_clock_glyphs(*font, CLOCK_BACKGROUND)) {
        require(font->glyph_for('.').has_value() && font->glyph_for(';').has_value());
        check_font(*font);
    }

    return 0;
}
