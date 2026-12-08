// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchTextPictures: the match's own text pictures,
// sized as WA.exe sizes its text objects, found again by the numbers records
// name.
#include <wh/renderer/match_view/text/match_text_pictures.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <utility>
#include <vector>

using wh::renderer::ImageId;
using wh::renderer::match_view::FontTextDriver;
using wh::renderer::match_view::LineText;
using wh::renderer::match_view::MatchTextPictures;
using wh::renderer::match_view::ObjectText;
using wh::renderer::match_view::ProjectileText;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextSizeError;
using wh::renderer::match_view::TimerText;

namespace {

// A font whose 'A' is 3 wide and 2 high in a cell of 10 (widest 4).
std::vector<std::uint8_t> record() {
    std::vector<std::uint8_t> bytes;
    const auto u16 = [&](std::uint32_t value) {
        bytes.push_back(static_cast<std::uint8_t>(value & 0xFF));
        bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFF));
    };
    const auto align4 = [&] {
        while (bytes.size() % 4 != 0) {
            bytes.push_back(0);
        }
    };
    u16(0x4E46);
    u16(0x1A54);
    u16(0);
    u16(0);
    u16(0x8008);
    u16(1);
    bytes.insert(bytes.end(), {200, 0, 0});
    std::array<std::uint8_t, 256> char_map{};
    char_map['A'] = 1;
    bytes.insert(bytes.end(), char_map.begin(), char_map.end());
    u16(10);
    u16(1);
    align4();
    u16(0);
    u16(1);
    u16(3);
    u16(2);
    u16(0);
    u16(0);
    bytes.insert(bytes.end(), {1, 1, 1, 1, 0, 1});
    align4();
    const auto size = static_cast<std::uint32_t>(bytes.size());

    for (std::size_t byte = 0; byte < 4; ++byte) {
        bytes.at(4 + byte) = static_cast<std::uint8_t>(size >> (8 * byte));
    }

    return bytes;
}

struct Fonts {
    wh::assets::Font face = [] {
        wh::assets::PaletteRegistry registry(1, 254);
        return wh::assets::read_font(record(), registry).value();
    }();
    std::vector<const wh::assets::Font*> table = std::vector<const wh::assets::Font*>(31, &face);
    FontTextDriver driver{table};

    // Every font but `missing`.
    explicit Fonts(std::int32_t missing = 0) {
        if (missing != 0) {
            table.at(static_cast<std::size_t>(missing - 1)) = nullptr;
        }
    }
};

TextRequest request() { return {.text = "A", .slot = 1, .background = 0, .border = 0, .alpha = 0x10000}; }

}  // namespace

TEST_CASE("the manager's texts are sized by their kinds and found by their numbers", "[match-text-pictures]") {
    Fonts fonts;
    auto made = MatchTextPictures::make(fonts.driver, 640, false);
    REQUIRE(made.has_value());
    MatchTextPictures& pictures = **made;
    const auto clock = pictures.render(TimerText::CLOCK, request());
    REQUIRE(clock.has_value());
    const auto clock_view = pictures.find(clock.value().image);
    REQUIRE(clock_view.has_value());
    CHECK(clock_view.value().width == 11 * 4 + 7);
    CHECK(clock_view.value().height == 11);

    const auto board = pictures.render(LineText::BOARD, request());
    REQUIRE(board.has_value());
    const auto board_view = pictures.find(board.value().image);
    REQUIRE(board_view.has_value());
    CHECK(board_view.value().width == 640);  // 1280 wanted: two lines of 640
    CHECK(board_view.value().height == 21);
    // Restarted, the board draws the same request into the same picture.
    pictures.restart(LineText::BOARD);
    CHECK(pictures.render(LineText::BOARD, request()) == board);

    CHECK(pictures.box().width() == 56);
    CHECK(pictures.box().height() == 42);
    CHECK(pictures.find(pictures.box_image()).value().width == 56);
}

TEST_CASE("a faded text is found by its own number once drawn", "[match-text-pictures]") {
    Fonts fonts;
    auto pictures = MatchTextPictures::make(fonts.driver, 640, false).value();
    const auto faded = pictures->render(TimerText::PHASE, {.text = "A", .slot = 1, .alpha = 0x8000});
    REQUIRE(faded.has_value());
    CHECK(pictures->find(faded.value().image).has_value());
    const auto opaque = pictures->render(TimerText::SPEED, request());
    REQUIRE(opaque.has_value());
    // The speed's faded number, not drawn yet, finds nothing.
    CHECK_FALSE(pictures->find(ImageId{static_cast<std::uint32_t>(opaque.value().image) + 1}).has_value());
}

TEST_CASE("each team's name and bar, the bar a line of the style's font high", "[match-text-pictures]") {
    Fonts fonts;
    const std::vector<std::uint8_t> flame_pixels(4, 7);
    const wh::renderer::ImageView flame{.width = 2, .height = 2, .stride = 2, .pixels = flame_pixels};
    auto pictures = MatchTextPictures::make(fonts.driver, 640, true, {flame, std::nullopt}).value();
    const auto name = pictures->name(3, request());
    REQUIRE(name.has_value());
    CHECK(pictures->find(name.value().image).value().width == 16 * 4 + 7);
    CHECK(pictures->bar(3).width() == 128);
    CHECK(pictures->bar(3).height() == 11);
    CHECK(pictures->find(pictures->bar_image(3)).value().width == 128);
    CHECK(pictures->flames(0).value().width == 2);
    CHECK_FALSE(pictures->flames(1).has_value());
    CHECK_FALSE(pictures->find(ImageId{0}).has_value());
}

TEST_CASE("each object's own pictures are made when drawn and forgotten with it", "[match-text-pictures]") {
    Fonts fonts;
    auto pictures = MatchTextPictures::make(fonts.driver, 640, false).value();
    const wh::sim::ObjectId mine{7};
    const wh::sim::ObjectId shot{8};
    const auto fuse = pictures->objects(mine).render(ObjectText::MINE_FUSE, request());
    REQUIRE(fuse.has_value());
    CHECK(pictures->find(fuse.value().image).value().width == 4 * 4 + 7);
    // The same object's pictures again, now kept.
    CHECK(pictures->objects(mine).render(ObjectText::MINE_FUSE, request()) == fuse);
    const auto distance = pictures->projectiles(shot).render(ProjectileText::DISTANCE, request());
    REQUIRE(distance.has_value());
    CHECK(pictures->find(distance.value().image).value().width == 3 * 4 + 7);
    CHECK(pictures->kept_objects() == 2);
    pictures->forget(mine);
    CHECK(pictures->kept_objects() == 1);
    CHECK_FALSE(pictures->find(fuse.value().image).has_value());
    CHECK(pictures->find(distance.value().image).has_value());
}

TEST_CASE("each score popup's text is its own, in kind 4 of its face, forgotten with it", "[match-text-pictures]") {
    Fonts fonts;
    auto pictures = MatchTextPictures::make(fonts.driver, 640, false).value();
    const auto first = pictures->popup(3, 1).render(request());
    REQUIRE(first.has_value());
    CHECK(pictures->find(first.value().image).value().width == 4 * 4 + 7);
    // The same popup's picture again, now kept.
    CHECK(pictures->popup(3, 1).render(request()) == first);
    CHECK(pictures->kept_popups() == 1);
    pictures->forget_popup(3);
    CHECK(pictures->kept_popups() == 0);
    CHECK_FALSE(pictures->find(first.value().image).has_value());
    // A popup never drawn has no picture to find.
    static_cast<void>(pictures->popup(4, 1));
    CHECK_FALSE(pictures->find(wh::renderer::ImageId{9999}).has_value());
    // Past the fonts' styles, or without the face's font, it is refused.
    CHECK(pictures->popup(5, 5).render(request()) == std::unexpected(TextImageError::FONT_SLOT_OUT_OF_TABLE));
    Fonts no_first(1);
    auto lacking = MatchTextPictures::make(no_first.driver, 640, false).value();
    CHECK(lacking->popup(1, 0).render(request()) == std::unexpected(TextImageError::NO_FONT));
}

TEST_CASE("a worm's texts and its icon box are its own", "[match-text-pictures]") {
    Fonts fonts;
    auto pictures = MatchTextPictures::make(fonts.driver, 640, false).value();
    const wh::sim::ObjectId worm{9};
    wh::renderer::match_view::WormPictures& own = pictures->worms(worm);
    const auto name = own.render(wh::renderer::match_view::WormText::NAME, request());
    REQUIRE(name.has_value());
    // A name's sixteen characters, as the board's names are sized.
    CHECK(pictures->find(name.value().image).value().width == 16 * 4 + 7);
    const auto health = own.render(wh::renderer::match_view::WormText::HEALTH, request());
    REQUIRE(health.has_value());
    CHECK(pictures->find(health.value().image).value().width == 4 * 4 + 7);
    // The box is made once, 30 by 30, and found by its number.
    const ImageId box = own.icon_box_image();
    CHECK(own.icon_box().width() == 30);
    CHECK(own.icon_box_image() == box);
    CHECK(pictures->find(box).value().height == 30);
    CHECK_FALSE(pictures->find(ImageId{std::to_underlying(box) + 1000}).has_value());
    CHECK(&pictures->worms(worm).icon_box() == &own.icon_box());
}

TEST_CASE("the teams' strip is 226 by 30 and the ready prompt a text of 19 in style 2", "[match-text-pictures]") {
    Fonts fonts;
    auto pictures = MatchTextPictures::make(fonts.driver, 640, false).value();
    wh::renderer::match_view::TeamPictures& teams = *pictures;
    CHECK(teams.strip().width() == 226);
    CHECK(teams.strip().height() == 30);
    CHECK(pictures->find(teams.strip_image()).value().height == 30);
    const auto ready = teams.render(request());
    REQUIRE(ready.has_value());
    // 19 characters of the widest 4, and the margin.
    CHECK(pictures->find(ready.value().image).value().width == 19 * 4 + 7);
}

TEST_CASE("missing fonts and no surface stop the pictures being made", "[match-text-pictures]") {
    const auto refused = [](std::int32_t missing, bool large, std::int32_t width) {
        Fonts fonts(missing);
        return MatchTextPictures::make(fonts.driver, width, large).error();
    };
    CHECK(refused(9, false, 640) == TextSizeError::NO_FONT);   // style 1's first font
    CHECK(refused(17, true, 640) == TextSizeError::NO_FONT);   // style 2's
    CHECK(refused(24, false, 640) == TextSizeError::NO_FONT);  // a turn clock text's style 3
    CHECK(refused(17, false, 640) == TextSizeError::NO_FONT);  // the board's style 2
    CHECK(refused(0, false, 0) == TextSizeError::NO_SURFACE);
}
