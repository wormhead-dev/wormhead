// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/text/text_image.hh>

#include <wh/renderer/raster/blit.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>
#include <span>

namespace wh::renderer::match_view {

namespace {

// A picture's rows: 8-bit, padded to 4 bytes.
std::int32_t stride_of(std::int32_t width) {
    constexpr std::int32_t ALIGN = 3;
    return (width + ALIGN) & ~ALIGN;
}

std::size_t bytes_of(std::int32_t width, std::int32_t height) {
    return static_cast<std::size_t>(stride_of(width)) * static_cast<std::size_t>(std::max(height, 0));
}

renderer::IndexedSurface surface_over(std::vector<std::uint8_t>& pixels, std::int32_t width, std::int32_t height) {
    return {width, height, stride_of(width), pixels};
}

// strncmp and strncpy's 0x100: a text is the bytes before its NUL, and the
// image keeps at most 256 of them.
constexpr std::size_t KEPT_BYTES = 0x100;

std::string_view c_string(std::string_view text) { return text.substr(0, text.find('\0')); }

std::string_view kept(std::string_view text) { return text.substr(0, std::min(text.size(), KEPT_BYTES)); }

// Each row's first stride / 4 dwords set to 0.
void clear_rows(renderer::IndexedSurface& surface, std::span<std::uint8_t> pixels) {
    constexpr std::size_t DWORD = 4;
    const std::size_t row_bytes = static_cast<std::size_t>(surface.stride()) / DWORD * DWORD;

    for (std::int32_t row = 0; row < surface.height(); ++row) {
        std::ranges::fill(
            pixels.subspan(static_cast<std::size_t>(row) * static_cast<std::size_t>(surface.stride()), row_bytes),
            std::uint8_t{0});
    }
}

// The box round a bordered text: its edges, its inner corners in the border
// colour and its outer corners cleared.
void box(renderer::IndexedSurface& surface, std::int32_t width, std::int32_t height, std::int32_t border) {
    constexpr std::int32_t CLEAR = 0;
    renderer::fill_row_clipped(surface, 1, width, 0, border);
    renderer::fill_row_clipped(surface, 1, width, height, border);
    renderer::fill_column_clipped(surface, 0, 1, height, border);
    renderer::fill_column_clipped(surface, width, 1, height, border);
    surface.put_pixel(1, 1, border);
    surface.put_pixel(width - 1, 1, border);
    surface.put_pixel(1, height - 1, border);
    surface.put_pixel(width - 1, height - 1, border);
    surface.put_pixel(0, 0, CLEAR);
    surface.put_pixel(width, 0, CLEAR);
    surface.put_pixel(0, height, CLEAR);
    surface.put_pixel(width, height, CLEAR);
}

// An ordered dither over the top left `width` by `height` pixels, rows `stride`
// apart: along each row an accumulator from `seed` adds `threshold` a pixel,
// and a pixel whose addition does not carry is set to 0; the seed steps by
// 0x66666667 a row.
void punch(std::span<std::uint8_t> pixels, std::int32_t stride, std::int32_t width, std::int32_t height,
           std::uint32_t seed, std::uint32_t threshold) {
    constexpr std::uint32_t ROW_STEP = 0x66666667;

    for (std::int32_t y = 0; y < height; ++y) {
        const auto row = pixels.subspan(static_cast<std::size_t>(y) * static_cast<std::size_t>(stride),
                                        static_cast<std::size_t>(width));
        std::uint32_t accumulator = seed;
        for (std::uint8_t& pixel : row) {
            const std::uint32_t before = accumulator;
            accumulator += threshold;

            if (accumulator >= before) {
                pixel = 0;
            }
        }

        seed += ROW_STEP;
    }
}

// The faded copy's dither for the alphas a text is drawn at (0.2 up to below
// 1.0): the text's rectangle, punched. The faded copy is clipped to its whole
// picture and the text never runs past it, so the clipping reduces to an empty
// rectangle drawing nothing.
void fade(const renderer::IndexedSurface& surface, std::span<std::uint8_t> pixels, std::int32_t width,
          std::int32_t height, std::uint32_t seed, std::int32_t alpha) {
    constexpr std::int32_t WHOLE_SHIFT = 16;

    if (width <= 0 || height <= 0) {
        return;
    }

    punch(pixels, surface.stride(), width, height, seed, static_cast<std::uint32_t>(alpha) << WHOLE_SHIFT);
}

}  // namespace

TextImage::TextImage(std::int32_t width, std::int32_t height, std::int32_t style, renderer::ImageId opaque,
                     renderer::ImageId faded)
    : width_(width)
    , height_(height)
    , style_(style)
    , opaque_id_(opaque)
    , faded_id_(faded)
    , opaque_pixels_(bytes_of(width, height), 0)
    , opaque_(surface_over(opaque_pixels_, width, height)) {}

TextImage::Shown TextImage::nothing_shown() {
    return {.text = {},
            .slot = static_cast<std::int32_t>(TEXT_SLOTS),
            .background = 0,
            .border = 0,
            .alpha = -1,
            .result = {}};
}

void TextImage::restart() {
    shown_ = nothing_shown();
    dither_seed_ = 0;
}

std::expected<TextResult, TextImageError> TextImage::render(const TextRequest& request, TextDriver& driver) {
    const std::string_view text = c_string(request.text);

    if (request.slot == shown_.slot && request.background == shown_.background && request.border == shown_.border &&
        request.alpha == shown_.alpha && kept(text) == shown_.text) {
        return shown_.result;
    }

    const std::int64_t table_index =
        (static_cast<std::int64_t>(style_) * static_cast<std::int64_t>(TEXT_SLOTS)) + request.slot;
    if (table_index < 0 || table_index >= static_cast<std::int64_t>(TEXT_FONTS.size())) {
        return std::unexpected(TextImageError::FONT_SLOT_OUT_OF_TABLE);
    }

    const std::int32_t font = TEXT_FONTS.at(static_cast<std::size_t>(table_index));

    if (request.background != 0) {
        renderer::fill_rect_clipped(opaque_, 0, 0, width_, height_, request.background);
    } else {
        clear_rows(opaque_, opaque_pixels_);
    }

    std::int32_t width = 0;
    std::int32_t height = 0;

    if (request.border != 0) {
        constexpr std::int32_t INSET = 4;
        constexpr std::int32_t BOX_MARGIN = 6;
        const auto first = driver.draw_string(font, opaque_, INSET, 0, text);
        if (!first) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        width = first->width;
        height = first->height;
        auto resume = static_cast<std::size_t>(first->stopped_at);
        if (resume < text.size()) {
            // The first line ends at the last space before where it stopped;
            // with no space before it, the second line starts there.
            if (text[resume] == ' ') {
                ++resume;
            } else {
                std::int32_t fitted = width;

                for (std::size_t index = resume; index-- > 0;) {
                    const auto advance = driver.char_advance(font, static_cast<std::uint8_t>(text[index]));
                    if (!advance) {
                        return std::unexpected(TextImageError::NO_FONT);
                    }

                    fitted -= *advance;

                    if (text[index] == ' ') {
                        resume = index + 1;
                        width = fitted;
                        break;
                    }
                }
            }

            const std::int32_t first_height = height;
            const std::int32_t first_width = width;
            const auto second = driver.draw_string(font, opaque_, INSET, first_height, text.substr(resume));
            if (!second) {
                return std::unexpected(TextImageError::NO_FONT);
            }

            width = std::max(first_width, second->width);
            height = second->height + first_height;
        }

        width += BOX_MARGIN;
        box(opaque_, width, height, request.border);
    } else {
        const auto drawn = driver.draw_string(font, opaque_, 0, 0, text);
        if (!drawn) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        width = drawn->width;
        height = drawn->height;
    }

    width = std::min(width + 1, width_);
    height = std::min(height + 1, height_);

    renderer::ImageId image = opaque_id_;
    constexpr std::int32_t OPAQUE_ALPHA = 0x10000;
    constexpr std::int32_t LEAST_ALPHA = 0x3333;

    if (request.alpha < OPAQUE_ALPHA && request.alpha != shown_.alpha) {
        if (!faded_) {
            faded_pixels_.assign(bytes_of(width_, height_), 0);
            faded_.emplace(surface_over(faded_pixels_, width_, height_));
        }

        // The copy's source and target are the same size: it always fits.
        [[maybe_unused]] const auto copied = renderer::blit_rect(*faded_, {.x = 0,
                                                                           .y = 0,
                                                                           .width = width,
                                                                           .height = height,
                                                                           .source = opaque_.view(),
                                                                           .source_x = 0,
                                                                           .source_y = 0,
                                                                           .table = nullptr,
                                                                           .transform = 0});
        fade(*faded_, faded_pixels_, width, height, dither_seed_, std::max(request.alpha, LEAST_ALPHA));
        constexpr std::uint32_t MULTIPLIER = 1664525;
        constexpr std::uint32_t INCREMENT = 1013904223;
        dither_seed_ = (dither_seed_ * MULTIPLIER) + INCREMENT;
        image = faded_id_;
    }

    shown_ = {.text = std::string(kept(text)),
              .slot = request.slot,
              .background = request.background,
              .border = request.border,
              .alpha = request.alpha,
              .result = {.image = image, .width = width, .height = height}};
    return shown_.result;
}

}  // namespace wh::renderer::match_view
