// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's score popups, flying landscape pixels, scatter
// rings and decor.
#include <wh/renderer/match_view/effects/debris_pool.hh>
#include <wh/renderer/match_view/effects/drifters.hh>
#include <wh/renderer/match_view/effects/score_popup.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::OutlinedDot;
using wh::renderer::SortKey;
using wh::renderer::WorldImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::DebrisPool;
using wh::renderer::match_view::ScorePopup;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;

namespace {

constexpr Fixed px(std::int32_t value) { return Fixed::from_int(value); }

class FakePicture final : public wh::renderer::match_view::PopupPicture {
public:
    std::expected<TextResult, TextImageError> render(const TextRequest& request) override {
        asked.emplace_back(request.text);

        if (fail) {
            return std::unexpected(*fail);
        }

        return TextResult{.image = ImageId{7}, .width = 12, .height = 9};
    }

    std::vector<std::string> asked;
    std::optional<TextImageError> fail;
};

// Land everywhere at x >= 100, nowhere else.
class Wall final : public wh::renderer::match_view::LandProbe {
public:
    [[nodiscard]] std::int32_t solid_at(std::int32_t x, std::int32_t /*y*/) const override { return x >= 100 ? 1 : 0; }
};

}  // namespace

TEST_CASE("a score popup rises, wobbles and goes at the water", "[effects][popup]") {
    ScorePopup popup{.text = "25", .x = px(10), .y = px(50), .speed_y = px(-1), .slot = 3, .handle = 4};
    std::uint32_t random = 1;
    REQUIRE(wh::renderer::match_view::step_score_popup(popup, 0, random));
    CHECK(popup.y == px(49));
    CHECK(random == (1U * 1664525U) + 1013904223U);
    ScorePopup sinking{.text = "", .y = px(1), .speed_y = px(-2)};
    CHECK_FALSE(wh::renderer::match_view::step_score_popup(sinking, 0, random));
}

TEST_CASE("a score popup is drawn ahead while above the water", "[effects][popup]") {
    const ScorePopup popup{
        .text = "25", .x = px(10), .y = px(50), .speed_x = px(2), .speed_y = px(-2), .slot = 3, .handle = 4};
    FakePicture picture;
    wh::renderer::DrawList list;
    REQUIRE(wh::renderer::match_view::draw_score_popup(popup, 0x8000, 0, 5, 6, picture, list).has_value());
    REQUIRE(list.records().size() == 1);
    CHECK(list.readable()[0] == 1);
    CHECK(std::get<WorldImage>(list.records()[0]) == WorldImage{.key = SortKey{0x150005},
                                                                .x = px(11),
                                                                .y = px(49),
                                                                .image = ImageId{7},
                                                                .source_right = 12,
                                                                .source_bottom = 9,
                                                                .blit_flags = 0});
    wh::renderer::DrawList under;
    REQUIRE(wh::renderer::match_view::draw_score_popup(popup, 0x8000, 49, 5, 6, picture, under).has_value());
    CHECK(under.records().empty());
    CHECK(picture.asked.size() == 1);
    picture.fail = TextImageError::NO_FONT;
    CHECK(wh::renderer::match_view::draw_score_popup(popup, 0, 0, 5, 6, picture, list) ==
          std::unexpected(TextImageError::NO_FONT));
}

TEST_CASE("landscape pixels fall, and go into the water or into land", "[effects][pixels]") {
    const Wall wall;
    DebrisPool pool;
    REQUIRE(pool.add(px(10), px(10), px(1), px(0), 9, wall));
    REQUIRE(pool.add(px(98), px(10), px(4), px(0), 9, wall));    // flies into the wall
    REQUIRE(pool.add(px(10), px(48), px(0), px(0), 9, wall));    // falls into the water
    REQUIRE(pool.add(px(150), px(10), px(0), px(0), 9, wall));   // starts inside, stays
    pool.tick(px(1), 48, wall);
    REQUIRE(pool.pixels().size() == 2);
    CHECK(pool.pixels()[0].x == px(11));
    CHECK(pool.pixels()[0].y == px(11));
    CHECK(pool.pixels()[1].inside_land == 1);

    for (std::size_t more = pool.pixels().size(); more < DebrisPool::CAPACITY; ++more) {
        REQUIRE(pool.add(px(0), px(0), px(0), px(0), 1, wall));
    }

    CHECK_FALSE(pool.add(px(0), px(0), px(0), px(0), 1, wall));
}

TEST_CASE("landscape pixels are drawn as outlined dots, the gone ones dropped", "[effects][pixels]") {
    const Wall wall;
    DebrisPool pool;
    REQUIRE(pool.add(px(10), px(10), px(2), px(0), 9, wall));
    REQUIRE(pool.add(px(99), px(10), px(4), px(0), 7, wall));  // half a step on, it is in the wall
    REQUIRE(pool.add(px(20), px(47), px(0), px(4), 5, wall));  // replaced by the next and not drawn now
    wh::renderer::DrawList list;
    pool.draw(0x8000, 48, wall, list);
    REQUIRE(list.records().size() == 1);
    CHECK(std::get<OutlinedDot>(list.records()[0]) ==
          OutlinedDot{.key = SortKey{0x60000}, .fill_colour = 9, .outline_colour = 9, .x = px(11), .y = px(10)});
    CHECK(pool.pixels().size() == 2);
}

TEST_CASE("a scatter ring is drawn ahead while young, its lift first on the older logic", "[effects][rings]") {
    wh::renderer::match_view::ScatterRing ring{.x = px(10),
                                               .y = px(20),
                                               .speed_x = px(2),
                                               .speed_y = px(2),
                                               .age = 0x8000,
                                               .age_step = 0x2000,
                                               .sprite = 0x200260,
                                               .key = SortKey{0x70001},
                                               .lift = px(-2)};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_scatter_ring(ring, 0x8000, list);
    ring.lift_first = true;
    wh::renderer::match_view::draw_scatter_ring(ring, 0x8000, list);
    ring.age = 0x10000;
    wh::renderer::match_view::draw_scatter_ring(ring, 0x8000, list);
    REQUIRE(list.records().size() == 2);
    CHECK(std::get<WorldSprite>(list.records()[0]) ==
          WorldSprite{.key = SortKey{0x70001}, .x = px(11), .y = px(21), .sprite = 0x200260, .phase = 0x9000});
    CHECK(std::get<WorldSprite>(list.records()[1]).y == px(20));
}

TEST_CASE("decor drifts with ten times the wind, only at the highest detail", "[effects][decor]") {
    const wh::renderer::match_view::Decor decor{.key = SortKey{0x190000},
                                                .phase = 5,
                                                .sprite = 616,
                                                .x = px(10),
                                                .y = px(30),
                                                .drift = px(1),
                                                .wind = Fixed::from_raw(0x1999)};
    wh::renderer::DrawList list;
    wh::renderer::match_view::draw_decor(decor, 0x10000, 4, list);
    CHECK(list.records().empty());
    wh::renderer::match_view::draw_decor(decor, 0x10000, 5, list);
    REQUIRE(list.records().size() == 1);
    CHECK(std::get<WorldSprite>(list.records()[0]) ==
          WorldSprite{.key = SortKey{0x190000}, .x = px(11), .y = px(30), .sprite = 616, .phase = 5});
}

TEST_CASE("a drawn pixel below the water goes; one that started in land stays", "[effects][pixels]") {
    const auto wall = std::make_unique<Wall>();
    const std::unique_ptr<wh::renderer::match_view::LandProbe> probe = std::make_unique<Wall>();
    DebrisPool pool;
    REQUIRE(pool.add(px(150), px(10), px(0), px(0), 3, *probe));  // inside the wall from the start
    REQUIRE(pool.add(px(20), px(47), px(0), px(4), 5, *wall));
    wh::renderer::DrawList list;
    pool.draw(0x8000, 48, *wall, list);
    CHECK(list.records().size() == 1);
    CHECK(pool.pixels().size() == 1);
}

TEST_CASE("landscape pixels are put back as a pool held them", "[effects][pixels]") {
    const Wall wall;
    DebrisPool pool;
    const wh::renderer::match_view::DebrisPixel inside{.x = px(10), .y = px(10), .colour = 4, .inside_land = 1};

    for (std::size_t added = 0; added < DebrisPool::CAPACITY; ++added) {
        REQUIRE(pool.restore(inside));
    }

    CHECK_FALSE(pool.restore(inside));
    CHECK(pool.pixels()[0] == inside);
    wh::renderer::DrawList list;
    pool.draw(0, 48, wall, list);
    CHECK(list.records().size() == DebrisPool::CAPACITY);
}

TEST_CASE("a drowned worm's figure is a popup in its colour's font of the style the text size picks",
          "[effects][popup]") {
    const wh::sim::DamageFigureRises figure{.x = px(5), .y = px(9), .text = {'1', '2', '3'}, .colour = 2, .handle = 4};
    // Style 1's slot 2 is font 11, of face 1 and slot 2; style 2's is font 19.
    CHECK(wh::renderer::match_view::score_popup(figure, false, 7) ==
          ScorePopup{.text = "123", .x = px(5), .y = px(9), .slot = 2, .handle = 4, .face = 1, .picture = 7});
    CHECK(wh::renderer::match_view::score_popup(figure, true, 8).value().face == 2);
    // Slot 9 of a style is font 0, of face 5 and slot 10.
    wh::sim::DamageFigureRises last = figure;
    last.colour = 9;
    CHECK(wh::renderer::match_view::score_popup(last, false, 0).value().slot == 10);
    CHECK(wh::renderer::match_view::score_popup(last, false, 0).value().face == 5);
    // All sixteen letters when the text has no end.
    wh::sim::DamageFigureRises long_text = figure;
    long_text.text.fill('9');
    CHECK(wh::renderer::match_view::score_popup(long_text, false, 0).value().text == std::string(16, '9'));

    // A colour past the style's ten slots makes none.
    for (const std::int32_t colour : {-1, 10}) {
        wh::sim::DamageFigureRises past = figure;
        past.colour = colour;
        CHECK_FALSE(wh::renderer::match_view::score_popup(past, false, 0).has_value());
    }
}
