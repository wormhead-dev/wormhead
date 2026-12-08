// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MenuView: a picture's choices and its pointer, and
// the text measure the choices are laid out by
#include <wh/renderer/match_view/hud/menu_view.hh>

#include <support/menu_font.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <string>

using wh::renderer::match_view::MenuPointer;
using wh::renderer::match_view::MenuView;
using wh::renderer::match_view::Selection;
using namespace wh::renderer::match_view::testing;

namespace {

constexpr std::int32_t BACKDROP = 7;
constexpr std::int32_t FRAME = 9;
constexpr std::int32_t BAR = 5;

// A driver with the menu font as every id but 31.
struct Fonts {
    wh::assets::Font face = menu_font();
    std::array<const wh::assets::Font*, 30> table{};
    wh::renderer::match_view::FontTextDriver driver{table};

    Fonts() { table.fill(&face); }
};

}  // namespace

TEST_CASE("a text measures its glyphs' widths plus one and its spaces", "[menu-view]") {
    const Fonts fonts;
    const auto size = wh::renderer::match_view::measure_text(fonts.driver, 15, "AB c");
    CHECK(size.value().width == (3 * MENU_GLYPH_ADVANCE) + MENU_SPACE_ADVANCE);
    CHECK(size.value().height == MENU_LINE_HEIGHT);
    CHECK(wh::renderer::match_view::measure_text(fonts.driver, 15, std::string("A\0BB", 4)).value().width ==
          MENU_GLYPH_ADVANCE);
    CHECK_FALSE(wh::renderer::match_view::measure_text(fonts.driver, 31, "A").has_value());
}

TEST_CASE("a view starts with its pointer hidden in the middle", "[menu-view]") {
    MenuView view(100, 40, BACKDROP, FRAME);
    CHECK(view.pointer_x() == 50);
    CHECK(view.pointer_y() == 20);
    CHECK_FALSE(view.pointer_shown());
    CHECK(view.width() == 100);
    CHECK(view.height() == 40);
    view.move_pointer(1000, -1000);
    CHECK(view.pointer_x() == 100);
    CHECK(view.pointer_y() == 0);
    CHECK(view.pointer_shown());
    view.move_pointer(-1000, 1000);
    CHECK(view.pointer_x() == 0);
    CHECK(view.pointer_y() == 40);
    view.restart(60, 30, false);
    CHECK(view.pointer_y() == 30);
    CHECK_FALSE(view.pointer_shown());
    view.restart(60, 30, true);
    CHECK(view.pointer_x() == 30);
    CHECK(view.pointer_y() == 15);
    view.bound(10, 12);
    CHECK(view.pointer_x() == 10);
    CHECK(view.pointer_y() == 12);
}

TEST_CASE("a choice's box is around its text, a slider's runs to the picture's right", "[menu-view]") {
    Fonts fonts;
    MenuView view(100, 40, BACKDROP, FRAME);
    REQUIRE(view.add(fonts.driver, 50, 3, "AB", 4, true));
    REQUIRE(view.add(fonts.driver, 6, 4, "VOL", 20, false, BAR));
    const MenuView::Item& choice = view.items().at(0);
    CHECK(choice.choice == 3);
    CHECK(choice.text == "AB");
    CHECK(choice.text_x == 46);
    CHECK(choice.text_y == 4);
    CHECK(choice.left == 43);
    CHECK(choice.top == 4);
    CHECK(choice.right == 55);
    CHECK(choice.bottom == 15);
    CHECK_FALSE(choice.slider);
    const MenuView::Item& slider = view.items().at(1);
    CHECK(slider.left == 19);
    CHECK(slider.top == 21);
    CHECK(slider.right == 95);
    CHECK(slider.bottom == 30);
    CHECK(slider.slider);
    CHECK(slider.slider_colour == BAR);
    // No font 15, or a full view.
    std::array<const wh::assets::Font*, 1> none{};
    const wh::renderer::match_view::FontTextDriver empty(none);
    CHECK_FALSE(view.add(empty, 0, 0, "A", 0, false));

    for (std::size_t added = view.items().size(); added < wh::renderer::match_view::MENU_ITEM_CAPACITY; ++added) {
        REQUIRE(view.add(fonts.driver, 0, 9, "A", 0, false));
    }

    CHECK_FALSE(view.add(fonts.driver, 0, 9, "A", 0, false));
}

TEST_CASE("the pointer goes to the middle of the last choice 0", "[menu-view]") {
    Fonts fonts;
    MenuView view(100, 60, BACKDROP, FRAME);
    REQUIRE(view.add(fonts.driver, 10, 1, "A", 0, false));
    REQUIRE(view.add(fonts.driver, 10, 0, "A", 20, false));
    REQUIRE(view.add(fonts.driver, 30, 0, "AA", 40, false));
    view.point_at_first();
    CHECK(view.pointer_shown());
    CHECK(view.pointer_x() == (27 + 39) / 2);
    CHECK(view.pointer_y() == (40 + 51) / 2);
}

TEST_CASE("a press picks the choice under the pointer, or moves a slider", "[menu-view]") {
    Fonts fonts;
    MenuView view(100, 40, BACKDROP, FRAME);
    REQUIRE(view.add(fonts.driver, 50, 3, "AB", 4, true));
    REQUIRE(view.add(fonts.driver, 6, 4, "VOL", 20, false, BAR));
    std::int32_t value = 123;
    // Off every box.
    view.move_pointer(-50, -20);
    CHECK(view.hit(view.pointer_x(), view.pointer_y()) == -1);
    CHECK(view.select(value) == Selection{});
    // The box's edges are in it.
    CHECK(view.hit(43, 4) == 0);
    CHECK(view.hit(55, 15) == 0);
    CHECK(view.hit(56, 15) == -1);
    view.move_pointer(43, 4);
    CHECK(view.select(value) == Selection{.kind = Selection::Kind::CHOICE, .choice = 3});
    CHECK(value == 123);
    // Along the slider: its start, its far end and past it.
    view.move_pointer(19 + 3 - 43, 25 - 4);
    CHECK(view.select(value).kind == Selection::Kind::SLIDER);
    CHECK(value == 0);
    // The slider holds the button, wherever the pointer goes.
    CHECK(view.hit(0, 0) == 1);
    view.move_pointer(100, 0);
    static_cast<void>(view.select(value));
    CHECK(value == 0x10000);
    view.move_pointer(-100, 0);
    static_cast<void>(view.select(value));
    CHECK(value == 0);
    view.move_pointer(19 + 3 + 38, 0);
    static_cast<void>(view.select(value));
    CHECK(value == (38 << 16) / (95 - 19 - 5));
    view.let_go();
    CHECK(view.hit(0, 0) == -1);
}

TEST_CASE("a slider that is the first choice reads as nothing pressed", "[menu-view]") {
    Fonts fonts;
    MenuView view(100, 40, BACKDROP, FRAME);
    REQUIRE(view.add(fonts.driver, 0, 4, "V", 0, false, BAR));
    std::int32_t value = 0;
    view.move_pointer(0, -15);
    CHECK(view.select(value) == Selection{});
    CHECK(value == (42 << 16) / 85);
    // A bar too short to have a length is never read.
    MenuView narrow(15, 40, BACKDROP, FRAME);
    REQUIRE(narrow.add(fonts.driver, 0, 7, "A", 0, false));
    REQUIRE(narrow.add(fonts.driver, 0, 4, "A", 0, false, BAR));
    narrow.move_pointer(-5, -15);
    value = 77;
    CHECK(narrow.select(value) == Selection{.kind = Selection::Kind::CHOICE, .choice = 7});
    narrow.move_pointer(5, 0);
    CHECK(narrow.hit(narrow.pointer_x(), narrow.pointer_y()) == 1);
    CHECK(narrow.select(value) == Selection{});
    CHECK(value == 77);
}

TEST_CASE("the view draws the choices whose pointing changed, framing the one under the pointer", "[menu-view]") {
    Fonts fonts;
    wh::renderer::IndexedSurface picture(100, 40);
    MenuView view(100, 40, BACKDROP, FRAME);
    REQUIRE(view.add(fonts.driver, 10, 0, "AB", 2, false));
    REQUIRE(view.add(fonts.driver, 6, 4, "V", 20, false, BAR));
    view.draw(picture, fonts.driver, 0x8000);
    // Unpointed: the box in the backdrop, the text drawn, the bar half full.
    CHECK(picture.at(7, 2) == BACKDROP);
    CHECK(picture.at(19, 13) == BACKDROP);
    CHECK(picture.at(10, 3) != 0);
    const MenuView::Item& slider = view.items().at(1);
    CHECK(picture.at(slider.left + 3, slider.top + 3) == BAR);
    const std::int32_t filled = (0x8000 * (100 - slider.left - 10)) >> 16;
    CHECK(picture.at(slider.left + 3 + filled - 1, slider.top + 3) == BAR);
    CHECK(picture.at(slider.left + 3 + filled, slider.top + 3) == BACKDROP);
    CHECK(view.items().at(0).drawn == MenuPointer::AWAY);
    // Nothing changed: nothing is drawn again.
    picture.put_pixel(7, 2, 0);
    view.draw(picture, fonts.driver, 0x8000);
    CHECK(picture.at(7, 2) == 0);
    // The pointer over the first choice frames it; off it, the frame is
    // cleared.
    view.move_pointer(10 - 50, 5 - 20);
    view.draw(picture, fonts.driver, 0x8000);
    CHECK(picture.at(7, 2) == FRAME);
    CHECK(view.items().at(0).drawn == MenuPointer::OVER);
    view.move_pointer(0, 30);
    view.draw(picture, fonts.driver, 0x8000);
    CHECK(picture.at(7, 2) == BACKDROP);
    // A hidden pointer points at nothing.
    MenuView hidden(100, 40, BACKDROP, FRAME);
    REQUIRE(hidden.add(fonts.driver, 40, 0, "A", 15, false));
    hidden.draw(picture, fonts.driver, 0);
    CHECK(hidden.items().at(0).drawn == MenuPointer::AWAY);
}
