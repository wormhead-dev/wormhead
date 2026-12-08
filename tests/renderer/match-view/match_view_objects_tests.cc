// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's objects: oil drums, gravestones and
// mines drawn at the look-ahead's place, each before its children, in the
// tree's order.
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::WorldImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::MatchView;
using wh::renderer::match_view::ObjectDrawError;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr std::uint32_t DRUM_SPRITE = 110;  // oildrum1.spr
constexpr std::uint32_t MINE_SPRITE = 47;   // mineoff.spr
constexpr std::int32_t TEAM_GRAVE = 3;      // the roster's gravestone plus one
constexpr ImageId OWN_GRAVE{55};

sim::EntityBase at(std::int32_t x, std::int32_t y) {
    sim::EntityBase entity{};
    entity.block.x = Fixed::from_int(x);
    entity.block.y = Fixed::from_int(y);
    return entity;
}

struct Fixture {
    fakes::MatchFixture base;
    sim::ObjectId team_id{};

    Fixture() {
        sim::MatchState& match = *base.match;
        const sim::ObjectId root = match.objects.root();
        sim::OilDrum drum{};
        drum.entity = at(10, 20);
        drum.block.push_damage_limit = 50;
        static_cast<void>(match.objects.add(root, drum));
        team_id = match.objects.add(root, sim::Team{});
        sim::Gravestone grave{};
        grave.entity = at(30, 40);
        grave.block.team = 1;
        static_cast<void>(match.objects.add(team_id, grave));
        sim::Mine mine{};
        mine.entity = at(50, 60);
        static_cast<void>(match.objects.add(root, mine));
        base.settings->roster[0].grave = TEAM_GRAVE;
    }

    [[nodiscard]] MatchView view() const { return MatchView({.settings = *base.settings, .panel_wanted = true}); }
};

std::vector<WorldSprite> sprites_of(const wh::renderer::DrawList& list) {
    std::vector<WorldSprite> sprites;

    for (const auto& record : list.records()) {
        if (const auto* sprite = std::get_if<WorldSprite>(&record)) {
            sprites.push_back(*sprite);
        }
    }

    return sprites;
}

}  // namespace

TEST_CASE("drums, gravestones and mines draw in the tree's order, where the look-ahead puts them",
          "[match-view][objects]") {
    const Fixture fixture;
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, list)));
    const std::vector<WorldSprite> sprites = sprites_of(list);
    REQUIRE(sprites.size() == 3);
    CHECK(sprites[0].sprite == DRUM_SPRITE);
    CHECK(sprites[0].x == Fixed::from_int(10));
    CHECK(sprites[0].y == Fixed::from_int(20));
    CHECK(sprites[1].sprite == TEAM_GRAVE + 13);
    CHECK(sprites[1].x == Fixed::from_int(30));
    CHECK(sprites[2].sprite == MINE_SPRITE);
    CHECK(sprites[2].y == Fixed::from_int(60));
}

TEST_CASE("a team's own gravestone picture when it has no sprite", "[match-view][objects]") {
    Fixture fixture;
    fixture.base.settings->roster[0].grave = 0;
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    pictures.match.graves[0][0] = {.image = OWN_GRAVE, .width = 20, .height = 30};
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, list)));
    bool own = false;

    for (const auto& record : list.records()) {
        if (const auto* image = std::get_if<WorldImage>(&record)) {
            own = own || image->image == OWN_GRAVE;
        }
    }

    CHECK(own);
}

TEST_CASE("an object's refusal is told once, the others still drawn", "[match-view][objects]") {
    Fixture fixture;
    sim::OilDrum dented{};
    dented.block.push_damage_limit = 0;  // WA.exe's division faults
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), dented));
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), dented));
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    CHECK(view.frame(*fixture.base.match, fakes::input(), pictures.match, list).objects ==
          ObjectDrawError::DENT_DIVIDE_FAULT);
    CHECK(sprites_of(list).size() == 3);
}

TEST_CASE("a precise mine's fuse label goes through the objects' pictures", "[match-view][objects]") {
    Fixture fixture;
    fixture.base.settings->plays_recording = 1;
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.look.precise = true;
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, input, pictures.match, list)));
    CHECK(pictures.store.object_texts.texts.size() == 1);
    pictures.store.object_texts.fail = true;
    CHECK(view.frame(*fixture.base.match, input, pictures.match, list).objects == ObjectDrawError::TEXT_NO_FONT);
}
