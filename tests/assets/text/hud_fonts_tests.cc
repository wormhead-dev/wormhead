// SPDX-License-Identifier: GPL-3.0-or-later
// wh::assets::hud_fonts: the registration list, the style table and the
// extension tables.
#include <wh/assets/text/hud_fonts.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

TEST_CASE("the match registers 28 fonts in order", "[hud_fonts]") {
    const auto files = wh::assets::hud_font_files();
    REQUIRE(files.size() == 28);

    for (std::size_t index = 0; index < files.size(); ++index) {
        CHECK(files[index].id == index + 1);
        CHECK(files[index].file.ends_with(".fnt"));
    }

    CHECK(files[0].file == "smlred1.fnt");
    CHECK(files[27].file == "digiwht.fnt");
    CHECK(files[27].id == wh::assets::CLOCK_FONT_ID);
}

TEST_CASE("a HUD style picks a font per family and colour", "[hud_fonts]") {
    CHECK(wh::assets::hud_text_font(0, 0) == 1);
    CHECK(wh::assets::hud_text_font(1, 6) == 15);
    CHECK(wh::assets::hud_text_font(2, 7) == 23);
    CHECK(wh::assets::hud_text_font(3, 8) == 26);
    CHECK(wh::assets::hud_text_font(4, 3) == 28);
    CHECK(wh::assets::hud_text_font(4, 9) == 0);
    CHECK(wh::assets::hud_text_font(5, 0) == 0);
    CHECK(wh::assets::hud_text_font(0, 10) == 0);
}

TEST_CASE("fonts 1-23 are extended in their team colour", "[hud_fonts]") {
    CHECK(wh::assets::hud_font_extension_charset().size() == 60);
    CHECK(wh::assets::hud_font_extension_charset()[0] == 0xBF);
    CHECK(wh::assets::hud_font_extension_charset()[53] == 0x0A);
    CHECK(wh::assets::hud_font_extension_file(1) == "Data\\Gfx\\FontExt\\sml2.fex");
    CHECK(wh::assets::hud_font_extension_file(16) == "Data\\Gfx\\FontExt\\std2.fex");
    CHECK(wh::assets::hud_font_extension_file(23) == "Data\\Gfx\\FontExt\\med2.fex");
    CHECK_FALSE(wh::assets::hud_font_extension_file(0).has_value());
    CHECK_FALSE(wh::assets::hud_font_extension_file(24).has_value());
    CHECK(wh::assets::hud_font_extension_colour_slot(1) == 1);
    CHECK(wh::assets::hud_font_extension_colour_slot(7) == 9);
    CHECK(wh::assets::hud_font_extension_colour_slot(8) == 7);
    CHECK_FALSE(wh::assets::hud_font_extension_colour_slot(28).has_value());
    CHECK_FALSE(wh::assets::hud_font_extension_colour_slot(0).has_value());
}
