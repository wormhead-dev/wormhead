// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's arrows, gas clouds, decor sprites,
// strikes' carriers and Dragon Balls in the tree's order.
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr std::uint32_t ARROW_SPRITE = 46;  // arrow.spr
constexpr std::uint32_t RING_SPRITE = 0x200260;
constexpr std::uint32_t DECOR_SPRITE = 300;
constexpr std::uint32_t CARRIER_SPRITE = 0x2A0;
constexpr std::uint32_t BALL_SPRITE = 0x1F0;
constexpr std::uint32_t MIRRORED = 0x40000;

std::vector<std::uint32_t> sprites_of(const wh::renderer::DrawList& list) {
    std::vector<std::uint32_t> sprites;

    for (const auto& record : list.records()) {
        if (const auto* sprite = std::get_if<WorldSprite>(&record)) {
            sprites.push_back(sprite->sprite);
        }
    }

    return sprites;
}

}  // namespace

TEST_CASE("arrows, gas clouds and decor draw in the tree's order; decor at the highest detail only",
          "[match-view][kinds]") {
    fakes::MatchFixture fixture;
    sim::MatchState& match = *fixture.match;
    const sim::ObjectId root = match.objects.root();
    sim::Arrow arrow{};
    arrow.entity.block.speed_x = Fixed::from_int(2);
    static_cast<void>(match.objects.add(root, arrow));
    sim::GasCloud cloud{};
    cloud.block.sprite = static_cast<std::int32_t>(RING_SPRITE);
    static_cast<void>(match.objects.add(root, cloud));
    sim::Decor decor{};
    decor.block.sprite = static_cast<std::int32_t>(DECOR_SPRITE);
    static_cast<void>(match.objects.add(root, decor));
    fakes::Pictures pictures;

    MatchView detailed({.settings = *fixture.settings, .landscape = {.detail = 5}});
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(detailed.frame(match, fakes::input(), pictures.match, list)));
    CHECK(sprites_of(list) == std::vector<std::uint32_t>{ARROW_SPRITE, RING_SPRITE, DECOR_SPRITE});

    MatchView plain({.settings = *fixture.settings, .landscape = {.detail = 4}});
    wh::renderer::DrawList fewer;
    CHECK(fakes::nothing_refused(plain.frame(match, fakes::input(), pictures.match, fewer)));
    CHECK(sprites_of(fewer) == std::vector<std::uint32_t>{ARROW_SPRITE, RING_SPRITE});
}

TEST_CASE("a strike's carrier and a Dragon Ball draw in the tree's order, mirrored as they fly",
          "[match-view][kinds]") {
    fakes::MatchFixture fixture;
    sim::MatchState& match = *fixture.match;
    const sim::ObjectId root = match.objects.root();
    sim::AirStrike strike{};
    strike.block.weapon.one_by_one = static_cast<std::int32_t>(CARRIER_SPRITE);
    strike.block.launch.speed_x = Fixed::from_int(1);
    static_cast<void>(match.objects.add(root, strike));
    sim::DragonBall ball{};
    ball.block.sprite = static_cast<std::int32_t>(BALL_SPRITE);
    ball.block.launch.speed_x = Fixed::from_int(-1);
    static_cast<void>(match.objects.add(root, ball));
    fakes::Pictures pictures;
    MatchView view({.settings = *fixture.settings});
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(match, fakes::input(), pictures.match, list)));
    CHECK(sprites_of(list) == std::vector<std::uint32_t>{CARRIER_SPRITE | MIRRORED, BALL_SPRITE | MIRRORED});
}
