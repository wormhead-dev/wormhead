// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/renderer/match_view/hud/menu_view.hh>

#include <wh/math/fixed.hh>
#include <wh/math/wrapping.hh>
#include <wh/renderer/raster/clipped.hh>

#include <algorithm>

namespace wh::renderer::match_view {

namespace {

using math::wrapping_add;
using math::wrapping_sub;

constexpr std::int32_t TEXT_LEFT_MARGIN = 3;  // a box starts 3 pixels left of its text
constexpr std::int32_t SLIDER_RIGHT_MARGIN = 5;  // a slider's box ends 5 pixels short of the picture's right edge
constexpr std::int32_t BAR_INSET = 3;            // a slider's bar inside its box
constexpr std::int32_t BAR_INSET_FAR = 2;
constexpr std::int32_t BAR_SPARE = 10;        // the picture's width the full bar leaves out, from its box's left
constexpr std::int32_t SPAN_SPARE = 5;        // the box's width the pointer's place along it leaves out

// A box's four sides, its bottom row and right column included.
void outline(renderer::IndexedSurface& picture, const MenuView::Item& item, std::int32_t colour) {
    renderer::fill_row_clipped(picture, item.left, item.right, item.top, colour);
    renderer::fill_row_clipped(picture, item.left, item.right, item.bottom, colour);
    renderer::fill_column_clipped(picture, item.left, item.top, item.bottom + 1, colour);
    renderer::fill_column_clipped(picture, item.right, item.top, item.bottom + 1, colour);
}

}  // namespace

std::optional<TextSize> measure_text(const FontTextDriver& fonts, std::int32_t id, std::string_view text) {
    const assets::Font* const font = fonts.font(id);
    if (font == nullptr) {
        return std::nullopt;
    }

    TextSize size{.width = 0, .height = font->line_height()};

    for (const char character : text) {
        if (character == '\0') {
            break;
        }

        const auto glyph = font->glyph_for(static_cast<std::uint8_t>(character));
        const std::int32_t advance = glyph ? font->glyphs()[*glyph].width + 1 : font->space_advance();
        size.width = wrapping_add(size.width, advance);
    }

    return size;
}

MenuView::MenuView(std::int32_t width, std::int32_t height, std::int32_t backdrop, std::int32_t frame)
    : backdrop_(backdrop)
    , frame_(frame)
    , pointer_x_(width / 2)
    , pointer_y_(height / 2)
    , width_(width)
    , height_(height)
    , picture_width_(width) {}

void MenuView::keep_pointer_in() {
    pointer_x_ = std::max(pointer_x_, 0);
    pointer_y_ = std::max(pointer_y_, 0);
    pointer_x_ = std::min(pointer_x_, width_);
    pointer_y_ = std::min(pointer_y_, height_);
}

void MenuView::restart(std::int32_t picture_width, std::int32_t picture_height, bool pointer_in_middle) {
    pointer_shown_ = false;
    picture_width_ = picture_width;
    width_ = picture_width;
    height_ = picture_height;

    if (pointer_in_middle) {
        pointer_x_ = picture_width / 2;
        pointer_y_ = picture_height / 2;
    } else {
        keep_pointer_in();
    }

    held_ = 0;
    items_.clear();
}

bool MenuView::add(const FontTextDriver& fonts, std::int32_t x, std::int32_t choice, std::string_view text,
                   std::int32_t y, bool centred, std::optional<std::int32_t> slider_colour) {
    if (items_.size() >= MENU_ITEM_CAPACITY) {
        return false;
    }

    const auto size = measure_text(fonts, MENU_TEXT_FONT, text);
    if (!size) {
        return false;
    }

    if (centred) {
        x = wrapping_sub(x, size->width / 2);
    }

    Item item{.choice = choice,
              .text = std::string(text.substr(0, text.find('\0'))),
              .text_x = x,
              .text_y = y,
              .left = wrapping_sub(x, TEXT_LEFT_MARGIN),
              .top = y,
              .right = wrapping_add(wrapping_add(size->width, x), 1),
              .bottom = wrapping_add(wrapping_add(size->height, y), 1)};

    if (slider_colour) {
        // The bar from the text's end to the picture's right edge less 5.
        item.left = wrapping_add(wrapping_add(size->width, x), 1);
        item.top = wrapping_add(y, 1);
        item.right = wrapping_sub(picture_width_, SLIDER_RIGHT_MARGIN);
        item.bottom = wrapping_add(y, size->height);
        item.slider = true;
        item.slider_colour = *slider_colour;
    }

    items_.push_back(std::move(item));
    return true;
}

void MenuView::bound(std::int32_t width, std::int32_t height) {
    width_ = width;
    height_ = height;
    keep_pointer_in();
}

void MenuView::point_at_first() {
    for (const Item& item : items_) {
        if (item.choice != 0) {
            continue;
        }

        pointer_x_ = wrapping_add(item.left, item.right) / 2;
        pointer_shown_ = true;
        pointer_y_ = wrapping_add(item.top, item.bottom) / 2;
    }
}

void MenuView::move_pointer(std::int32_t dx, std::int32_t dy) {
    pointer_x_ = wrapping_add(pointer_x_, dx);
    pointer_y_ = wrapping_add(pointer_y_, dy);
    pointer_shown_ = true;
    keep_pointer_in();
}

std::int32_t MenuView::hit(std::int32_t x, std::int32_t y) const {
    if (held_ != 0) {
        return held_;
    }

    for (std::size_t index = 0; index < items_.size(); ++index) {
        const Item& item = items_[index];
        if (x >= item.left && y >= item.top && x <= item.right && y <= item.bottom) {
            return static_cast<std::int32_t>(index);
        }
    }

    return -1;
}

Selection MenuView::select(std::int32_t& value) {
    const std::int32_t index = hit(pointer_x_, pointer_y_);
    if (index < 0) {
        return {};
    }

    Item& item = items_[static_cast<std::size_t>(index)];
    if (!item.slider) {
        return {.kind = Selection::Kind::CHOICE, .choice = item.choice};
    }

    const std::int32_t span = wrapping_sub(wrapping_sub(item.right, item.left), SPAN_SPARE);

    // WA.exe divides by the span unchecked; a box that narrow is never built.
    if (span == 0) {
        return {};
    }

    const auto along = static_cast<std::int32_t>(
        static_cast<std::uint32_t>(wrapping_sub(wrapping_sub(pointer_x_, item.left), TEXT_LEFT_MARGIN))
        << math::Fixed::WHOLE_SHIFT);
    value = std::clamp(along / span, 0, math::Fixed::ONE_RAW);
    item.drawn = MenuPointer::UNKNOWN;
    held_ = index;
    // The press reads as -index: nothing for a slider that is the first item.
    return index == 0 ? Selection{} : Selection{.kind = Selection::Kind::SLIDER, .choice = 0};
}

void MenuView::draw(renderer::IndexedSurface& picture, TextDriver& text, std::int32_t slider_value) {
    for (Item& item : items_) {
        item.pointed = MenuPointer::AWAY;
    }

    if (pointer_shown_) {
        const std::int32_t index = hit(pointer_x_, pointer_y_);
        if (index >= 0) {
            items_[static_cast<std::size_t>(index)].pointed = MenuPointer::OVER;
        }
    }

    // Every changed text, cleared frame and bar first, then the new frames:
    // two boxes may share an edge.
    for (const Item& item : items_) {
        if (item.drawn == item.pointed) {
            continue;
        }

        static_cast<void>(text.draw_string(item.pointed != MenuPointer::AWAY ? item.pointed_font : item.plain_font,
                                           picture, item.text_x, item.text_y, item.text));

        if (item.pointed == MenuPointer::AWAY) {
            outline(picture, item, backdrop_);
        }

        if (item.slider) {
            renderer::fill_rect_clipped(picture, wrapping_add(item.left, BAR_INSET), wrapping_add(item.top, BAR_INSET),
                                        wrapping_sub(item.right, BAR_INSET_FAR),
                                        wrapping_sub(item.bottom, BAR_INSET_FAR), backdrop_);
            const std::int32_t bar_width = wrapping_sub(wrapping_sub(picture.width(), item.left), BAR_SPARE);
            const auto filled = static_cast<std::int32_t>((static_cast<std::int64_t>(slider_value) * bar_width) >>
                                                          math::Fixed::WHOLE_SHIFT);
            renderer::fill_rect_clipped(picture, wrapping_add(item.left, BAR_INSET), wrapping_add(item.top, BAR_INSET),
                                        wrapping_add(filled, wrapping_add(item.left, BAR_INSET)),
                                        wrapping_sub(item.bottom, BAR_INSET_FAR), item.slider_colour);
        }
    }

    for (Item& item : items_) {
        if (item.drawn == item.pointed) {
            continue;
        }

        if (item.pointed == MenuPointer::OVER) {
            outline(picture, item, frame_);
        }

        item.drawn = item.pointed;
    }
}

}  // namespace wh::renderer::match_view
