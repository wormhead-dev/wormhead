// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/text/font_driver.hh>

#include <wh/math/wrapping.hh>

namespace wh::renderer::match_view {

namespace {

constexpr std::uint32_t FONT_ID_MASK = 0xFFFF;
constexpr std::int32_t FLAGS_SHIFT = 16;
constexpr std::int32_t BACKWARD_FLAG = 2;
constexpr std::int32_t PICTURE_MARGIN = 7;

}  // namespace

const assets::Font* FontTextDriver::font(std::int32_t id) const {
    const auto index = static_cast<std::size_t>(static_cast<std::uint32_t>(id) - 1U);
    return index < FONT_TABLE_SIZE && index < fonts_.size() ? fonts_[index] : nullptr;
}

// The driver's string drawing.
std::optional<TextDriver::Drawn> FontTextDriver::draw_string(std::int32_t font_id, renderer::IndexedSurface& surface,
                                                             std::int32_t x, std::int32_t y, std::string_view text) {
    const assets::Font* const face =
        font(static_cast<std::int32_t>(static_cast<std::uint32_t>(font_id) & FONT_ID_MASK));
    if (face == nullptr) {
        return std::nullopt;
    }

    const auto direction = ((font_id >> FLAGS_SHIFT) & BACKWARD_FLAG) != 0 ? assets::TextDirection::BACKWARD
                                                                           : assets::TextDirection::FORWARD;
    assets::TextSurface pixels{
        .pixels = surface.bytes(), .stride = surface.stride(), .width = surface.width(), .height = surface.height()};
    const auto drawn = face->draw(pixels, x, y, text, direction);
    if (!drawn) {
        return Drawn{.stopped_at = 0, .width = 0, .height = face->line_height()};
    }

    return Drawn{.stopped_at = drawn->stopped_at, .width = drawn->advance, .height = face->line_height()};
}

// The driver's character measuring.
std::optional<std::int32_t> FontTextDriver::char_advance(std::int32_t font_id, std::uint8_t character) {
    const assets::Font* const face = font(font_id);
    if (face == nullptr) {
        return std::nullopt;
    }

    return face->char_advance(character);
}

// The size a text picture is made at.
std::expected<TextImageSize, TextSizeError> text_image_size(const FontTextDriver& fonts, std::int32_t kind,
                                                            std::int32_t style, std::int32_t surface_width) {
    const auto first = static_cast<std::size_t>(static_cast<std::uint32_t>(style)) * TEXT_SLOTS;
    if (first >= TEXT_FONTS.size()) {
        return std::unexpected(TextSizeError::STYLE_OUT_OF_TABLE);
    }

    const assets::Font* const face = fonts.font(TEXT_FONTS.at(first));
    if (face == nullptr) {
        return std::unexpected(TextSizeError::NO_FONT);
    }

    if (surface_width <= 0) {
        return std::unexpected(TextSizeError::NO_SURFACE);
    }

    TextImageSize size{
        .width = kind >= 0 ? math::wrapping_add(math::wrapping_mul(kind, face->max_char_width()), PICTURE_MARGIN)
                           : math::wrapping_sub(0, kind),
        .height = face->line_height()};

    if (size.width > surface_width) {
        size.height = math::wrapping_mul(size.height, (size.width - 1) / surface_width + 1);
        size.width = surface_width;
    }

    size.height = math::wrapping_add(size.height, 1);
    return size;
}

}  // namespace wh::renderer::match_view
