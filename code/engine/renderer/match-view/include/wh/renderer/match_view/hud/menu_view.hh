// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's menu views: a picture's choices, each a line of
// text in a box, and the pointer that moves over them. The Escape menu and its
// confirmation are one each, over their own pictures. A choice is framed while
// the pointer is over it; a slider's bar is filled to its value and follows the
// pointer while the button is held on it.
//
// The text is measured in font 15 and drawn in 16, or 15 under the pointer.
#pragma once

#include <wh/renderer/match_view/text/font_driver.hh>
#include <wh/renderer/raster/indexed_surface.hh>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wh::renderer::match_view {

// A view holds at most 16 choices.
inline constexpr std::size_t MENU_ITEM_CAPACITY = 16;
inline constexpr std::int32_t MENU_TEXT_FONT = 15;   // measured, and drawn under the pointer
inline constexpr std::int32_t MENU_PLAIN_FONT = 16;  // drawn elsewhere

// Whether the pointer is over a menu item.
enum class MenuPointer : std::int32_t {
    UNKNOWN = -1,
    AWAY = 0,
    OVER = 1,
};

// The width and the line height the game measures `text` at in font `id`: each
// character's glyph width + 1, or the font's space advance without a glyph, up
// to the first NUL; nothing without the font (ids 1 to 31).
struct TextSize {
    std::int32_t width = 0;
    std::int32_t height = 0;

    friend constexpr bool operator==(const TextSize&, const TextSize&) = default;
};

[[nodiscard]] std::optional<TextSize> measure_text(const FontTextDriver& fonts, std::int32_t id, std::string_view text);

// What a press on the view chose.
struct Selection {
    enum class Kind : std::uint8_t {
        NOTHING,  // 0: no choice under the pointer
        CHOICE,   // 1: `choice`
        SLIDER,   // negative: a slider took the pointer's place as its value
    };
    Kind kind = Kind::NOTHING;
    std::int32_t choice = 0;

    friend constexpr bool operator==(const Selection&, const Selection&) = default;
};

class MenuView {
public:
    struct Item {
        std::int32_t choice = 0;
        std::string text{};
        std::int32_t text_x = 0;
        std::int32_t text_y = 0;
        // The box the pointer hits, edges included.
        std::int32_t left = 0;
        std::int32_t top = 0;
        std::int32_t right = 0;
        std::int32_t bottom = 0;
        std::int32_t plain_font = MENU_PLAIN_FONT;
        std::int32_t pointed_font = MENU_TEXT_FONT;
        // Whether the pointer was over it when it was last drawn (UNKNOWN to
        // draw it again); and whether it is now.
        MenuPointer drawn = MenuPointer::UNKNOWN;
        MenuPointer pointed = MenuPointer::UNKNOWN;
        // A slider's (its value is the caller's); its bar's colour
        bool slider = false;
        std::int32_t slider_colour = 0;

        friend bool operator==(const Item&, const Item&) = default;
    };

    // A view over a picture `width` by `height`, its pointer in the middle and
    // hidden. `backdrop` is the picture's colour and `frame` the box around the
    // choice under the pointer.
    MenuView(std::int32_t width, std::int32_t height, std::int32_t backdrop, std::int32_t frame);

    // The view starts again over its whole picture (`picture_width` by
    // `picture_height`) with no choices: the pointer hidden, and in the
    // middle or kept where it is, within the picture.
    void restart(std::int32_t picture_width, std::int32_t picture_height, bool pointer_in_middle);
    // A choice whose text starts at (`x`, `y`), or is centred on `x`; a
    // slider's box runs from the text's end to 5 pixels short of the picture's
    // right edge. False when the view is full or font 15 is missing.
    bool add(const FontTextDriver& fonts, std::int32_t x, std::int32_t choice, std::string_view text, std::int32_t y,
             bool centred, std::optional<std::int32_t> slider_colour = std::nullopt);
    // The part the pointer keeps to (its far corner; its near one from 0).
    void bound(std::int32_t width, std::int32_t height);
    // The pointer shown over the middle of choice 0's box (the last such
    // choice).
    void point_at_first();
    // The pointer moved by (`dx`, `dy`) and shown, within the bounds.
    void move_pointer(std::int32_t dx, std::int32_t dy);

    // The slider the button holds, or else the first choice whose box holds
    // (`x`, `y`), or -1.
    [[nodiscard]] std::int32_t hit(std::int32_t x, std::int32_t y) const;
    // A press at the pointer. A slider takes the pointer's place along its bar
    // as `value` (16.16, 0 to 1.0) and holds the button.
    Selection select(std::int32_t& value);

    // The button is up: no slider holds it.
    void let_go() { held_ = 0; }

    // Every choice whose pointing changed is drawn again into `picture`, its
    // text in its font, its frame cleared and a slider's bar filled to
    // `slider_value` (16.16); then the frames of those now under the pointer.
    void draw(renderer::IndexedSurface& picture, TextDriver& text, std::int32_t slider_value);

    [[nodiscard]] std::int32_t pointer_x() const { return pointer_x_; }

    [[nodiscard]] std::int32_t pointer_y() const { return pointer_y_; }

    [[nodiscard]] bool pointer_shown() const { return pointer_shown_; }

    [[nodiscard]] std::int32_t width() const { return width_; }

    [[nodiscard]] std::int32_t height() const { return height_; }

    [[nodiscard]] const std::vector<Item>& items() const { return items_; }

private:
    void keep_pointer_in();

    std::int32_t backdrop_ = 0;
    std::int32_t frame_ = 0;
    std::int32_t pointer_x_ = 0;
    std::int32_t pointer_y_ = 0;
    bool pointer_shown_ = false;
    std::int32_t width_ = 0;
    std::int32_t height_ = 0;
    std::int32_t held_ = 0;       // the slider the button holds, 0 for none
    std::int32_t picture_width_ = 0;  // the picture's
    std::vector<Item> items_;
};

}  // namespace wh::renderer::match_view
