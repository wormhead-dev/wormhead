// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's worms: message RENDER's drawings in order,
// the eased values the view keeps (taken from the match after each step, eased
// at each display tick), the weapon's icon in the worm's box, and what a
// drowned or hidden worm leaves out.
#include <wh/math/fixed.hh>
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::WorldImage;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

struct Fixture {
    fakes::MatchFixture base;
    sim::ObjectId worm_id{};
    std::vector<std::uint8_t> icon_pixels = std::vector<std::uint8_t>(std::size_t{32} * 32, 5);
    std::array<std::optional<wh::renderer::ImageView>, 2> icons{};

    Fixture() {
        sim::MatchState& match = *base.match;
        sim::Worm worm{};
        worm.entity.block.x = Fixed::from_int(40);
        worm.entity.block.y = Fixed::from_int(50);
        worm.entity.block.state = 101;
        worm.block.team = 1;
        worm.block.slot = 1;
        worm.block.facing = 1;
        worm.block.name_text = {'B', 'o', 'b'};
        worm.block.health_text = {'1', '0', '0'};
        worm_id = match.objects.add(match.objects.root(), worm);
        icons.at(1) = wh::renderer::ImageView{.width = 32, .height = 32, .stride = 32, .pixels = icon_pixels};
    }

    [[nodiscard]] MatchView view() const { return MatchView({.settings = *base.settings, .panel_wanted = true}); }

    sim::Worm& worm() { return std::get<sim::Worm>(base.match->objects.at(worm_id).kind); }
};

struct Drawn {
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    wh::renderer::match_view::FrameRefusals refusals;

    bool texts_have(const std::string& text) const {
        return std::ranges::contains(pictures.store.worm_texts.texts, text);
    }
};

Drawn frame(MatchView& view, Fixture& fixture, std::span<const std::optional<wh::renderer::ImageView>> icons = {},
            const wh::renderer::match_view::FrameInput& input = fakes::input()) {
    Drawn drawn;
    drawn.pictures.match.weapon_icons = icons;
    drawn.refusals = view.frame(*fixture.base.match, input, drawn.pictures.match, drawn.list);
    return drawn;
}

bool shows_box(const wh::renderer::DrawList& list) {
    return std::ranges::any_of(list.records(), [](const auto& record) {
        const auto* image = std::get_if<WorldImage>(&record);
        return image != nullptr && image->image == wh::renderer::ImageId{fakes::ICON_BOX_ID};
    });
}

}  // namespace

TEST_CASE("a worm draws its body and its tags", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    const Drawn drawn = frame(view, fixture);
    CHECK_FALSE(drawn.refusals.worms.has_value());
    CHECK(drawn.texts_have("Bob"));
    CHECK(drawn.texts_have("100"));
    CHECK_FALSE(drawn.list.records().empty());
    // Right of the view's centre it leans the frame left by one.
    CHECK(view.lean() == -1);
    // With its turn, left of the centre: 100 the other way.
    fixture.worm().block.has_turn = 1;
    fixture.worm().entity.block.x = Fixed::from_int(-10);
    static_cast<void>(frame(view, fixture));
    CHECK(view.lean() == 100);
}

TEST_CASE("an idle worm's line is wh-sim's: the view's message PRESENTATION queues none", "[match-view][worms]") {
    Fixture fixture;
    sim::Worm& worm = fixture.worm();
    worm.block.has_turn = 1;
    worm.block.idle_ticks = 600;
    fixture.base.match->data.frame.frame = 31;
    MatchView view = fixture.view();
    static_cast<void>(frame(view, fixture));
    view.presentation(*fixture.base.match);
    // wh-sim's present_worm queues the line; the view eases the worm's
    // tags and aim back in and queues nothing.
    CHECK(view.take_sounds().empty());
}

TEST_CASE("a drowned worm leaves its tags out; state AWAITING_SPAWN draws nothing", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    fixture.worm().entity.block.drowned = 1;
    CHECK_FALSE(frame(view, fixture).texts_have("Bob"));
    fixture.worm().entity.block.drowned = 0;
    fixture.worm().block.placement_owed = 1;
    CHECK(frame(view, fixture).texts_have("Bob"));
    fixture.worm().entity.block.state = 100;
    const Drawn hidden = frame(view, fixture);
    CHECK(hidden.pictures.store.worm_texts.texts.empty());
}

TEST_CASE("a rolling worm without a roll factor is refused, the rest of it drawn", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    fixture.worm().entity.block.state = 115;
    // A second refused worm keeps the first refusal.
    sim::Worm second = fixture.worm();
    second.block.name_text = {'A', 'n', 'n'};
    static_cast<void>(fixture.base.match->objects.add(fixture.base.match->objects.root(), second));
    const Drawn drawn = frame(view, fixture);
    CHECK(drawn.refusals.worms == wh::renderer::match_view::WormDrawError::ROLL_WITHOUT_FACTOR);
    CHECK(drawn.texts_have("Bob"));
    CHECK(drawn.texts_have("Ann"));
}

TEST_CASE("the weapon's icon pops up in the worm's box as the view eases it", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    view.after_step(*fixture.base.match);
    CHECK_FALSE(shows_box(frame(view, fixture, fixture.icons).list));
    // The step writes the icon and its pop's target; the display ticks ease
    // it up.
    fixture.worm().shown.icon_weapon = wh::ids::Weapon::BAZOOKA;
    sim::write_target(fixture.worm().shown, sim::ShownValue::ICON_POP, fixture.worm().shown.icon_pop, Fixed::ONE_RAW);
    fixture.worm().block.active = 1;
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    const Drawn drawn = frame(view, fixture, fixture.icons);
    CHECK_FALSE(drawn.refusals.worm_icons.has_value());
    CHECK(shows_box(drawn.list));
    // An icon whose pixels are short is refused, once for two worms.
    const std::array<std::uint8_t, 1> short_pixels{1};
    const std::array<std::optional<wh::renderer::ImageView>, 2> short_icons{
        std::nullopt, wh::renderer::ImageView{.width = 32, .height = 32, .stride = 32, .pixels = short_pixels}};
    const sim::ObjectId second =
        fixture.base.match->objects.add(fixture.base.match->objects.root(), sim::Worm{fixture.worm()});
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(frame(view, fixture, short_icons).refusals.worm_icons.has_value());
    // Removed, a worm is passed over by the display ticks until the step
    // that forgets it.
    fixture.base.match->objects.remove(second);
    view.presentation(*fixture.base.match);
    fixture.base.match->objects.sweep();
    view.presentation(*fixture.base.match);
    view.after_step(*fixture.base.match);
    // Gone, its look goes too.
    fixture.base.match->objects.remove(fixture.worm_id);
    fixture.base.match->objects.sweep();
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(frame(view, fixture).pictures.store.worm_texts.texts.empty());
}

TEST_CASE("objects numbered anew lose their looks and start them again at the next step", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    view.after_step(*fixture.base.match);
    // The worm's number now holds a crate, as a match taken over and
    // numbered anew may: its look is forgotten, the crate's starts at the
    // step after.
    fixture.base.match->objects.at(fixture.worm_id).kind = sim::Crate{};
    view.renumbered();
    view.presentation(*fixture.base.match);
    CHECK(view.take_sounds().empty());
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(frame(view, fixture).pictures.store.worm_texts.texts.empty());
}

TEST_CASE("after a reload each object's look starts again, whatever kind had its number before",
          "[match-view][worms]") {
    Fixture fixture;
    sim::MatchState& match = *fixture.base.match;
    const sim::ObjectId crate = match.objects.add(match.objects.root(), sim::Crate{});
    MatchView view = fixture.view();
    view.after_step(match);
    // An instant replay builds the match's objects again and numbers them
    // anew: the worm has the crate's old number, and the crate the worm's.
    std::swap(match.objects.at(fixture.worm_id).kind, match.objects.at(crate).kind);
    view.reloaded();
    view.presentation(match);
    view.after_step(match);
    view.presentation(match);
    const Drawn drawn = frame(view, fixture);
    CHECK_FALSE(drawn.refusals.worms.has_value());
    CHECK(drawn.texts_have("Bob"));
}

TEST_CASE("a reload puts away the weapon's icon a worm showed", "[match-view][worms]") {
    Fixture fixture;
    MatchView view = fixture.view();
    fixture.worm().shown.icon_weapon = wh::ids::Weapon::BAZOOKA;
    sim::write_target(fixture.worm().shown, sim::ShownValue::ICON_POP, fixture.worm().shown.icon_pop, Fixed::ONE_RAW);
    fixture.worm().block.active = 1;
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    REQUIRE(shows_box(frame(view, fixture, fixture.icons).list));
    // The worm built again shows no icon yet.
    fixture.worm().shown = {};
    view.reloaded();
    CHECK_FALSE(shows_box(frame(view, fixture, fixture.icons).list));
}

TEST_CASE("a worm on a rope draws the rope from its anchor", "[match-view][worms]") {
    Fixture fixture;
    fixture.worm().entity.block.projectile_physics = 1;
    fixture.worm().entity.block.arc_a = Fixed::from_int(40);
    fixture.worm().entity.block.arc_b = Fixed::from_int(10);
    MatchView view = fixture.view();
    const Drawn drawn = frame(view, fixture);
    CHECK_FALSE(drawn.refusals.worms.has_value());
    CHECK(std::ranges::any_of(drawn.list.records(), [](const auto& record) {
        return std::holds_alternative<wh::renderer::Polyline>(record) ||
               std::holds_alternative<wh::renderer::TwoColourPolyline>(record);
    }));
}

TEST_CASE("a worm's rope, and what it holds, take the highlight and text border colours", "[match-view][worms]") {
    Fixture fixture;
    fixture.worm().entity.block.projectile_physics = 1;
    fixture.worm().entity.block.arc_a = Fixed::from_int(40);
    fixture.worm().entity.block.arc_b = Fixed::from_int(10);
    fixture.worm().block.speech_bank = 2;
    // A rope held by its child, and one by a worm after it, all in the same
    // colours whatever their teams.
    sim::Worm child = fixture.worm();
    child.block.speech_bank = 4;
    sim::MatchState& match = *fixture.base.match;
    static_cast<void>(match.objects.add(fixture.worm_id, child));
    sim::Worm other = fixture.worm();
    other.block.speech_bank = 0;
    static_cast<void>(match.objects.add(match.objects.root(), other));
    wh::renderer::match_view::FrameInput input = fakes::input();
    for (std::size_t entry = 0; entry < input.look.palette.size(); ++entry) {
        input.look.palette.at(entry) = 100 + static_cast<std::int32_t>(entry);
    }

    const auto ropes = [](const wh::renderer::DrawList& list) {
        std::vector<std::pair<std::int32_t, std::int32_t>> colours;

        for (const auto& record : list.records()) {
            if (const auto* rope = std::get_if<wh::renderer::TwoColourPolyline>(&record)) {
                colours.emplace_back(rope->colour_a, rope->colour_b);
            }
        }

        return colours;
    };
    MatchView view = fixture.view();
    CHECK(ropes(frame(view, fixture, {}, input).list) ==
          std::vector<std::pair<std::int32_t, std::int32_t>>{{109, 107}, {109, 107}, {109, 107}});
}
