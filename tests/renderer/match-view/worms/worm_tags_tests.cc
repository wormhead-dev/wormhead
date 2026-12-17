// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's worm texts: the tags, the damage figure and the
// off-map marker, and the decimal digits WA.exe writes them with.
#include <wh/renderer/match_view/worms/worm_tags.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::IndexedSurface;
using wh::renderer::Record;
using wh::renderer::SortKey;
using wh::renderer::WorldImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::TextImage;
using wh::renderer::match_view::WormDrawError;
using wh::renderer::match_view::WormScene;
using wh::renderer::match_view::WormTexts;
namespace renderer = wh::renderer;

namespace {

// A font whose characters are two pixels apart and three tall.
class TestDriver final : public wh::renderer::match_view::TextDriver {
public:
    std::vector<std::string> drawn;

    std::optional<Drawn> draw_string(std::int32_t font, IndexedSurface&, std::int32_t x, std::int32_t,
                                     std::string_view text) override {
        if (font == 0) {
            return std::nullopt;
        }

        drawn.emplace_back(text);
        return Drawn{.stopped_at = static_cast<std::int32_t>(text.size()),
                     .width = x + (2 * static_cast<std::int32_t>(text.size())),
                     .height = 3};
    }

    std::optional<std::int32_t> char_advance(std::int32_t, std::uint8_t) override { return 2; }
};

ImageId opaque(std::uint32_t index) { return ImageId{10 + index}; }

WormTexts texts(std::int32_t style = 0, std::int32_t team_style = 0, std::int32_t health_style = 0) {
    const auto picture = [](std::int32_t text_style, std::uint32_t index) {
        return TextImage(64, 16, text_style, opaque(index), ImageId{20 + index});
    };
    return {picture(style, 0), picture(team_style, 1), picture(style, 2), picture(health_style, 3), picture(style, 4)};
}

WormScene tagged() {
    WormScene worm;
    worm.state = wh::sim::WormState::IDLE;
    worm.x = Fixed::from_int(100);
    worm.y = Fixed::from_int(200);
    worm.handle = 1;
    worm.team_colour = 2;
    worm.name = "Boggy";
    worm.team_name = "Team";
    worm.health = "100";
    worm.damage = "25";
    worm.tag_factor = 0x10000;
    worm.tag_target = 0x10000;
    worm.tag_background = 3;
    worm.tag_border = 4;
    worm.sick_border = 5;
    worm.logic_version = 500;
    worm.map_left = Fixed::from_int(0);
    worm.map_right = Fixed::from_int(1000);
    worm.map_top = Fixed::from_int(-100);
    return worm;
}

// A boxed text starts 4 px in and the box adds 6, then 1.
constexpr std::int32_t BOXED_EXTRA = 11;

constexpr SortKey NEAR_KEY{0xD0104};   // 4 * handle + 0xD0100
constexpr SortKey NAMES_KEY{0xD0105};  // 4 * handle + 0xD0101

WorldImage text_at(SortKey key, std::int32_t y, std::uint32_t picture, std::size_t length, std::uint32_t flags = 0) {
    return {.key = key,
            .x = Fixed::from_int(100),
            .y = Fixed::from_int(y),
            .image = opaque(picture),
            .source_right = (2 * static_cast<std::int32_t>(length)) + BOXED_EXTRA,
            .source_bottom = 4,
            .blit_flags = flags};
}

struct Drawn {
    std::vector<Record> records;
    std::expected<void, WormDrawError> result;
};

Drawn tags_of(const WormScene& worm, WormTexts pictures = texts()) {
    TestDriver driver;
    renderer::DrawList list;
    wh::renderer::match_view::WormTextImages images1(pictures, driver);
    const auto result = wh::renderer::match_view::draw_tags(worm, images1, list);
    return {{list.records().begin(), list.records().end()}, result};
}

std::vector<std::int32_t> ys_of(const std::vector<Record>& records) {
    std::vector<std::int32_t> ys;
    ys.reserve(records.size());

    for (const Record& record : records) {
        ys.push_back(std::get<WorldImage>(record).y.whole());
    }

    return ys;
}

}  // namespace

TEST_CASE("decimal digits as WA.exe writes them", "[worm-tags]") {
    CHECK(wh::renderer::match_view::decimal(0) == "0");
    CHECK(wh::renderer::match_view::decimal(123) == "123");
    CHECK(wh::renderer::match_view::decimal(-45) == "-45");
    // INT32_MIN stays negative: each remainder is negative.
    const std::string least = wh::renderer::match_view::decimal(std::numeric_limits<std::int32_t>::min());
    CHECK(least.size() == 11);
    CHECK(least.front() == '-');
    CHECK(least.back() == static_cast<char>('0' - 8));
}

TEST_CASE("the tags: the name, the team's name and the health, each a row above the last", "[worm-tags]") {
    const Drawn drawn = tags_of(tagged());
    REQUIRE(drawn.result.has_value());
    // Rows 17 apart: the name 42 px up, the team's name 58, the health 25.
    CHECK(drawn.records == std::vector<Record>{text_at(NAMES_KEY, 158, 0, 5), text_at(NAMES_KEY, 142, 1, 4),
                                               text_at(NEAR_KEY, 175, 3, 3)});
    WormScene wide = tagged();
    wide.wide_tag_rows = true;
    wide.tags_see_through = true;
    const Drawn wide_rows = tags_of(wide);
    CHECK(ys_of(wide_rows.records) == std::vector<std::int32_t>{150, 126, 175});
    CHECK(std::get<WorldImage>(wide_rows.records.front()).blit_flags == 0x4000000);
}

TEST_CASE("the tags ease to their height between steps", "[worm-tags]") {
    WormScene worm = tagged();
    worm.between_steps = 0x10000;
    const auto name_y = [&](std::int32_t factor, std::int32_t target) {
        worm.tag_factor = factor;
        worm.tag_target = target;
        return ys_of(tags_of(worm).records).front();
    };
    // The height scales y + 384 by the factor: at 1.0 the name is 42 px up.
    CHECK(name_y(0x10000, 0x10100) ==
          Fixed::from_raw(static_cast<std::int32_t>((std::int64_t{584 << 16} * 0x10100) >> 16)).whole() - 384 - 42);
    CHECK(name_y(0x8000, 0x10000) ==
          Fixed::from_raw(static_cast<std::int32_t>((std::int64_t{584 << 16} * 0x8666) >> 16)).whole() - 384 - 42);
    CHECK(name_y(0x10000, 0x10400) ==
          Fixed::from_raw(static_cast<std::int32_t>((std::int64_t{584 << 16} * 0x1020C) >> 16)).whole() - 384 - 42);
    CHECK(name_y(0x10400, 0x10000) ==
          Fixed::from_raw(static_cast<std::int32_t>((std::int64_t{584 << 16} * 0x101F4) >> 16)).whole() - 384 - 42);
    worm.tag_factor = 0;
    CHECK(tags_of(worm).records.empty());
}

TEST_CASE("the jet pack's fuel shows over the tags, which make room for it", "[worm-tags]") {
    WormScene worm = tagged();
    worm.state = wh::sim::WormState::JET_PACK;
    worm.jet_pack_fuel = 0x5FFFF;  // 5 and some
    const Drawn drawn = tags_of(worm);
    REQUIRE(drawn.records.size() == 4);
    CHECK(drawn.records.front() == Record{text_at(NEAR_KEY, 175, 2, 1)});
    CHECK(ys_of(drawn.records) == std::vector<std::int32_t>{175, 141, 125, 158});

    worm.tag_target = 0x8000;  // the tags not up yet: no room made
    worm.between_steps = 0;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{175, 158, 142, 175});

    // A held charge hides it, unless from logic version 487 the worm has no
    // turn.
    worm.charge_held = true;
    worm.has_turn = true;
    CHECK(tags_of(worm).records.size() == 3);
    worm.has_turn = false;
    CHECK(tags_of(worm).records.size() == 4);
    worm.logic_version = 486;
    worm.has_turn = false;
    CHECK(tags_of(worm).records.size() == 3);
    worm.charge_held = false;
    worm.jet_pack_fuel = 0;
    CHECK(tags_of(worm).records.size() == 3);
}

TEST_CASE("the tags blink for the worm whose turn it is, and in the sick border", "[worm-tags]") {
    WormScene worm = tagged();
    worm.frame_count = 25;  // the blink's on half
    worm.has_turn = true;
    worm.poisoned = true;
    TestDriver driver;
    WormTexts pictures = texts();
    renderer::DrawList list;
    wh::renderer::match_view::WormTextImages images2(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_tags(worm, images2, list).has_value());
    // Slot 6 of style 0 is font 7; the stand-in draws whatever the font.
    CHECK(driver.drawn.size() == 3);
    worm.turn_ending = true;
    worm.poisoned = false;
    wh::renderer::match_view::WormTextImages images3(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_tags(worm, images3, list).has_value());
    worm.frame_count = 0;  // the off half: neither blinks
    worm.turn_ending = false;
    worm.poisoned = true;
    wh::renderer::match_view::WormTextImages images4(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_tags(worm, images4, list).has_value());
}

TEST_CASE("hidden names show as '?', in slot 7 for the setting's first value", "[worm-tags]") {
    for (const std::int8_t hidden : {std::int8_t{1}, std::int8_t{2}, std::int8_t{-1}}) {
        WormScene worm = tagged();
        worm.names_hidden = hidden;
        TestDriver driver;
        WormTexts pictures = texts();
        renderer::DrawList list;
        wh::renderer::match_view::WormTextImages images5(pictures, driver);
        REQUIRE(wh::renderer::match_view::draw_tags(worm, images5, list).has_value());
        const std::string expected = hidden > 0 ? "?" : "Boggy";
        CHECK(driver.drawn.front() == expected);
    }
}

TEST_CASE("the tags can be compact, fewer, or left to a hidden or passive team", "[worm-tags]") {
    WormScene worm = tagged();
    worm.compact_tags = true;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{175, 159});

    worm = tagged();
    worm.tags_left_off = 1;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{158, 175});
    worm.tags_left_off = 2;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{175});
    worm.tags_left_off = 3;
    CHECK(tags_of(worm).records.empty());

    worm = tagged();
    worm.team_passive = true;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{160});
    worm.team_names_hidden = true;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{175});
    worm.team_passive = false;
    CHECK(ys_of(tags_of(worm).records) == std::vector<std::int32_t>{175});
}

TEST_CASE("a tag whose picture refuses its text stops the tags", "[worm-tags]") {
    WormScene worm = tagged();
    worm.team_colour = 9;  // slot 9: font 0
    CHECK(tags_of(worm).result.error() == WormDrawError::TEXT_NO_FONT);
    worm = tagged();
    CHECK(tags_of(worm, texts(0, 5)).result.error() == WormDrawError::TEXT_FONT_OUT_OF_TABLE);
    CHECK(tags_of(worm, texts(0, 0, 5)).result.error() == WormDrawError::TEXT_FONT_OUT_OF_TABLE);
    worm.state = wh::sim::WormState::JET_PACK;
    worm.jet_pack_fuel = 0x10000;
    CHECK(tags_of(worm, texts(5)).result.error() == WormDrawError::TEXT_FONT_OUT_OF_TABLE);
}

TEST_CASE("the damage figure rises from the worm at twice its pace, at most 55 px", "[worm-tags]") {
    WormScene worm = tagged();
    TestDriver driver;
    WormTexts pictures = texts();
    const auto damage = [&] {
        renderer::DrawList list;
        wh::renderer::match_view::WormTextImages images6(pictures, driver);
        REQUIRE(wh::renderer::match_view::draw_damage(worm, images6, list).has_value());
        return std::vector<Record>(list.records().begin(), list.records().end());
    };
    CHECK(damage().empty());
    worm.damage_showing = true;
    worm.damage_progress = 0x4000;  // a quarter: half way, 27.5 px
    CHECK(damage() == std::vector<Record>{WorldImage{SortKey{0xD0107}, Fixed::from_int(100),
                                                     Fixed::from_int(200 - 28 - 42), opaque(4), 15, 4, 0}});
    worm.damage_progress = 0x20000;
    CHECK(std::get<WorldImage>(damage().front()).y == Fixed::from_int(200 - 55 - 42));

    WormTexts refusing = texts(5);
    renderer::DrawList list;
    wh::renderer::match_view::WormTextImages images7(refusing, driver);
    CHECK(wh::renderer::match_view::draw_damage(worm, images7, list).error() == WormDrawError::TEXT_FONT_OUT_OF_TABLE);
}

TEST_CASE("a worm off the map shows a marker at the edge and how far it is", "[worm-tags]") {
    WormScene worm = tagged();
    TestDriver driver;
    WormTexts pictures = texts();
    const auto off_map = [&] {
        renderer::DrawList list;
        wh::renderer::match_view::WormTextImages images8(pictures, driver);
        REQUIRE(wh::renderer::match_view::draw_off_map(worm, images8, list).has_value());
        return std::vector<Record>(list.records().begin(), list.records().end());
    };
    CHECK(off_map().empty());
    worm.x = Fixed::from_int(-17);  // past the left edge's 16 px
    const std::vector<Record> resting = off_map();
    REQUIRE(resting.size() == 2);
    // The marker 48 px in, unturned; 65 px away, "6" over it.
    CHECK(resting[0] == Record{WorldSprite{SortKey{0xD0005}, Fixed::from_int(48), Fixed::from_int(200), 0x22, 0}});
    CHECK(resting[1] ==
          Record{WorldImage{SortKey{0xD0004}, Fixed::from_int(48), Fixed::from_int(200), opaque(4), 13, 4, 0}});
    CHECK(driver.drawn.back() == "6");

    worm.x = Fixed::from_int(1017);
    worm.speed_x = Fixed::from_int(2);  // flying right: turned a quarter, the text 32 px behind
    const std::vector<Record> flying = off_map();
    CHECK(std::get<WorldSprite>(flying[0]).x == Fixed::from_int(952));
    CHECK(std::get<WorldSprite>(flying[0]).phase == 0x4000);
    CHECK(std::get<WorldImage>(flying[1]).x == Fixed::from_int(920));

    worm.x = Fixed::from_int(500);
    worm.y = Fixed::from_int(-117);
    worm.speed_x = Fixed();
    worm.speed_y = Fixed::from_int(1);
    const std::vector<Record> above = off_map();
    CHECK(std::get<WorldSprite>(above[0]).y == Fixed::from_int(-52));
    CHECK(std::get<WorldSprite>(above[0]).phase == 0);

    WormTexts refusing = texts(5);
    renderer::DrawList list;
    wh::renderer::match_view::WormTextImages images9(refusing, driver);
    CHECK(wh::renderer::match_view::draw_off_map(worm, images9, list).error() == WormDrawError::TEXT_FONT_OUT_OF_TABLE);
}

TEST_CASE("a worm's pictures are owned through their interface", "[worm-tags]") {
    TestDriver driver;
    WormTexts pictures = texts();
    const std::unique_ptr<wh::renderer::match_view::WormTextPictures> owned =
        std::make_unique<wh::renderer::match_view::WormTextImages>(pictures, driver);
    CHECK(owned
              ->render(wh::renderer::match_view::WormText::TEAM,
                       {.text = "a", .slot = 0, .background = 0, .border = 0, .alpha = 0x10000})
              ->image == opaque(1));
}

TEST_CASE("worm tags, damage figures and off-map markers are readable marks", "[worm-tags]") {
    WormTexts pictures = texts();
    TestDriver driver;
    WormScene worm = tagged();

    renderer::DrawList tags;
    wh::renderer::match_view::WormTextImages tag_images(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_tags(worm, tag_images, tags).has_value());
    REQUIRE(!tags.records().empty());
    for (const std::uint8_t readable : tags.readable()) {
        CHECK(readable == 1);
    }

    worm.damage_showing = true;
    worm.damage_progress = 0x4000;
    renderer::DrawList damage;
    wh::renderer::match_view::WormTextImages damage_images(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_damage(worm, damage_images, damage).has_value());
    REQUIRE(damage.records().size() == 1);
    CHECK(damage.readable()[0] == 1);

    worm.x = Fixed::from_int(-17);
    renderer::DrawList off_map;
    wh::renderer::match_view::WormTextImages off_map_images(pictures, driver);
    REQUIRE(wh::renderer::match_view::draw_off_map(worm, off_map_images, off_map).has_value());
    REQUIRE(off_map.records().size() == 2);
    CHECK(off_map.readable()[0] == 1);
    CHECK(off_map.readable()[1] == 1);
}
