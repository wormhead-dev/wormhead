// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::TextImage: a line of text drawn, kept, boxed and
// wrapped, faded, and refused where WA.exe would read past its tables.
#include <wh/renderer/match_view/text/text_image.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

using wh::renderer::ImageId;
using wh::renderer::IndexedSurface;
using wh::renderer::match_view::TextImage;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

constexpr ImageId OPAQUE_ID{1};
constexpr ImageId FADED_ID{2};
constexpr std::int32_t OPAQUE = 0x10000;
constexpr std::int32_t ADVANCE = 2;
constexpr std::int32_t LINE = 3;

// A font whose characters are one pixel of their own byte, two pixels apart,
// three tall; it stops at the picture's right edge. Font 0 is missing.
class TestDriver final : public wh::renderer::match_view::TextDriver {
public:
    int draws = 0;
    int fail_draw = -1;    // the draw that finds no font
    bool fail_measure = false;
    std::optional<std::int32_t> width_override;

    std::optional<Drawn> draw_string(std::int32_t font, IndexedSurface& surface, std::int32_t x, std::int32_t y,
                                     std::string_view text) override {
        if (font == 0 || draws++ == fail_draw) {
            return std::nullopt;
        }

        std::int32_t position = x;
        std::size_t index = 0;
        for (; index < text.size() && position + ADVANCE <= surface.width(); ++index, position += ADVANCE) {
            surface.put_pixel(position, y, static_cast<std::uint8_t>(text[index]));
        }

        return Drawn{
            .stopped_at = static_cast<std::int32_t>(index), .width = width_override.value_or(position), .height = LINE};
    }

    std::optional<std::int32_t> char_advance(std::int32_t font, std::uint8_t) override {
        if (font == 0 || fail_measure) {
            return std::nullopt;
        }

        return ADVANCE;
    }
};

TextRequest plain(std::string_view text) {
    return {.text = text, .slot = 0, .background = 0, .border = 0, .alpha = OPAQUE};
}

TextRequest boxed(std::string_view text) {
    return {.text = text, .slot = 0, .background = 0, .border = 9, .alpha = OPAQUE};
}

}  // namespace

TEST_CASE("a line of text is drawn once and kept while the request does not change", "[text-image]") {
    TestDriver driver;
    TextImage image(20, 10, 0, OPAQUE_ID, FADED_ID);
    const TextResult drawn{OPAQUE_ID, 5, 4};  // the extent plus one
    CHECK(image.render(plain("ab"), driver) == drawn);
    CHECK(image.opaque().at(0, 0) == 'a');
    CHECK(image.opaque().at(2, 0) == 'b');
    CHECK(image.render(plain("ab"), driver) == drawn);
    CHECK(driver.draws == 1);
    TextRequest framed = plain("ab");
    framed.border = 9;
    REQUIRE(image.render(framed, driver).has_value());
    CHECK(driver.draws == 2);
    CHECK(image.render(plain("ab"), driver) == drawn);

    // Only the text before a NUL, and its first 256 bytes, count.
    CHECK(image.render(plain(std::string_view("ab\0cd", 5)), driver) == drawn);
    const std::string long_text(300, 'x');
    std::string other = long_text;
    other.back() = 'y';
    REQUIRE(image.render(plain(long_text), driver).has_value());
    const int before = driver.draws;
    REQUIRE(image.render(plain(other), driver).has_value());
    CHECK(driver.draws == before);
}

TEST_CASE("a background colour fills the picture behind the text, none clears it", "[text-image]") {
    TestDriver driver;
    TextImage image(6, 4, 0, OPAQUE_ID, FADED_ID);
    TextRequest request = plain("a");
    request.background = 5;
    REQUIRE(image.render(request, driver).has_value());
    CHECK(image.opaque().at(5, 3) == 5);
    CHECK(image.opaque().at(0, 0) == 'a');
    REQUIRE(image.render(plain("b"), driver).has_value());
    CHECK(image.opaque().at(5, 3) == 0);
}

TEST_CASE("the extent is kept within the picture", "[text-image]") {
    TestDriver driver;
    TextImage image(3, 2, 0, OPAQUE_ID, FADED_ID);
    CHECK(image.render(plain("ab"), driver) == TextResult{OPAQUE_ID, 3, 2});
}

TEST_CASE("a boxed text is drawn inset, framed and its outer corners cut", "[text-image]") {
    TestDriver driver;
    TextImage image(30, 10, 0, OPAQUE_ID, FADED_ID);
    // "ab" from x 4 reaches 8; the box adds 6.
    CHECK(image.render(boxed("ab"), driver) == TextResult{OPAQUE_ID, 15, 4});
    const IndexedSurface& picture = image.opaque();
    CHECK(picture.at(4, 0) == 9);  // the frame's top row is drawn over the text's
    CHECK(picture.at(1, 0) == 9);
    CHECK(picture.at(0, 0) == 0);
    CHECK(picture.at(14, 0) == 0);
    CHECK(picture.at(0, 1) == 9);
    CHECK(picture.at(14, 2) == 9);
    CHECK(picture.at(1, 1) == 9);
    CHECK(picture.at(13, 2) == 9);
    CHECK(picture.at(0, 3) == 0);
}

TEST_CASE("a boxed text too wide breaks at the last space before it stopped", "[text-image]") {
    TestDriver driver;
    // "ab cd" from x 4 stops at 'd' in a picture 12 wide; the break is the
    // space, the second line "cd" starts a line below.
    TextImage image(12, 10, 0, OPAQUE_ID, FADED_ID);
    CHECK(image.render(boxed("ab cd"), driver) == TextResult{OPAQUE_ID, 12, 7});
    CHECK(image.opaque().at(4, 3) == 'c');

    // Stopping on the space itself: the second line starts after it.
    TextImage at_space(9, 10, 0, OPAQUE_ID, FADED_ID);
    CHECK(at_space.render(boxed("ab cd"), driver) == TextResult{OPAQUE_ID, 9, 7});
    CHECK(at_space.opaque().at(6, 3) == 'd');

    // No space: the second line starts where the first stopped.
    TextImage no_space(10, 10, 0, OPAQUE_ID, FADED_ID);
    CHECK(no_space.render(boxed("abcdef"), driver) == TextResult{OPAQUE_ID, 10, 7});
    CHECK(no_space.opaque().at(4, 3) == 'd');
}

TEST_CASE("a faded text is a dithered copy, the dither stepping each time", "[text-image]") {
    TestDriver driver;
    TextImage image(8, 4, 0, OPAQUE_ID, FADED_ID);
    TextRequest request = plain("aa");
    request.background = 5;
    request.alpha = 0x4000;  // a quarter: every fourth pixel of a row kept, within the text's 5 x 4
    REQUIRE(image.render(request, driver).has_value());
    REQUIRE(image.faded().has_value());
    CHECK(image.render(request, driver)->image == FADED_ID);
    const IndexedSurface& faded = image.faded().value();
    CHECK(faded.at(0, 0) == 0);
    CHECK(faded.at(1, 0) == 0);
    CHECK(faded.at(2, 0) == 0);
    CHECK(faded.at(3, 0) == 5);
    CHECK(faded.at(2, 1) == 5);  // the next row's seed is 0x66666667
    CHECK(image.opaque().at(0, 0) == 'a');

    // The same alpha as the text shown last draws opaque (WA.exe's own quirk).
    request.text = "b";
    CHECK(image.render(request, driver)->image == OPAQUE_ID);
    // A fade below 0.2 is held at 0.2.
    request.alpha = 0;
    CHECK(image.render(request, driver)->image == FADED_ID);
    REQUIRE(image.faded().has_value());
    CHECK(image.faded().value().at(0, 0) == 0);
}

TEST_CASE("a restarted text keeps nothing and dithers from the first seed again", "[text-image]") {
    TestDriver driver;
    TextImage image(8, 4, 0, OPAQUE_ID, FADED_ID);
    TextRequest request = plain("aa");
    request.background = 5;
    request.alpha = 0x5555;
    REQUIRE(image.render(request, driver).has_value());
    request.alpha = 0x6000;
    REQUIRE(image.render(request, driver).has_value());  // the third seed comes next
    image.restart();
    const int draws = driver.draws;
    REQUIRE(image.render(request, driver).has_value());
    CHECK(driver.draws == draws + 1);  // drawn again: nothing was kept
    // From seed 0 a 0.375 dither keeps the row's third pixel, not its
    // second as the third seed (0x47502932) would.
    const IndexedSurface& faded = image.faded().value();
    CHECK(faded.at(1, 0) == 0);
    CHECK(faded.at(2, 0) == 'a');
    // Restarted, the same request is drawn again too.
    image.restart();
    REQUIRE(image.render(request, driver).has_value());
    CHECK(driver.draws == draws + 2);
}

TEST_CASE("an empty extent fades nothing", "[text-image]") {
    TestDriver driver;
    driver.width_override = -5;
    TextImage image(8, 4, 0, OPAQUE_ID, FADED_ID);
    TextRequest request = plain("a");
    request.alpha = 0x8000;
    CHECK(image.render(request, driver) == TextResult{FADED_ID, -4, 4});
    TextImage flat(8, 0, 0, OPAQUE_ID, FADED_ID);
    driver.width_override.reset();
    CHECK(flat.render(request, driver) == TextResult{FADED_ID, 3, 0});
}

TEST_CASE("a slot past the font table or a missing font is refused", "[text-image]") {
    TestDriver driver;
    TextImage last_style(8, 4, 4, OPAQUE_ID, FADED_ID);
    TextRequest request = plain("a");
    request.slot = 10;
    CHECK(last_style.render(request, driver).error() == TextImageError::FONT_SLOT_OUT_OF_TABLE);
    request.slot = -1;
    TextImage first_style(8, 4, 0, OPAQUE_ID, FADED_ID);
    CHECK(first_style.render(request, driver).error() == TextImageError::FONT_SLOT_OUT_OF_TABLE);
    request.slot = 9;  // font 0
    CHECK(first_style.render(request, driver).error() == TextImageError::NO_FONT);
    request.border = 9;
    CHECK(first_style.render(request, driver).error() == TextImageError::NO_FONT);

    TextImage narrow(10, 10, 0, OPAQUE_ID, FADED_ID);
    driver.fail_measure = true;
    CHECK(narrow.render(boxed("abcd ef"), driver).error() == TextImageError::NO_FONT);
    driver.fail_measure = false;
    driver.fail_draw = driver.draws + 1;  // the second line's
    CHECK(narrow.render(boxed("ab cdef"), driver).error() == TextImageError::NO_FONT);
}

TEST_CASE("a driver is owned through its interface", "[text-image]") {
    const std::unique_ptr<wh::renderer::match_view::TextDriver> owned = std::make_unique<TestDriver>();
    CHECK(owned->char_advance(1, 'a') == ADVANCE);
}
