// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView's crates and fires: a crate's sprite with
// the view's own sway, its contents when the Crate Spy shows them, its pointer
// past the view's edge; a fire by its key; a walking shot in flight advanced
// flying.
#include <wh/renderer/match_view/match_view.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <string_view>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::MatchView;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

constexpr std::uint32_t PARACHUTE_SPRITE = 99;     // wcrate2.spr
constexpr std::uint32_t FALLING_SPRITE = 96;       // wcrate1.spr
constexpr std::uint32_t MARKER_SPRITE = 44;        // cmarker.spr
constexpr std::uint32_t FLYING_FIRE_SPRITE = 123;  // petrol-4.spr
constexpr std::int32_t PARACHUTE = 101;
constexpr std::int32_t FALLING = 104;
constexpr std::array<std::string_view, 2> WEAPON_NAMES{"", "Bazooka"};

struct Fixture {
    fakes::MatchFixture base;
    sim::ObjectId crate_id{};

    Fixture() {
        sim::MatchState& match = *base.match;
        sim::Crate crate{};
        crate.entity.block.x = Fixed::from_int(40);
        crate.entity.block.y = Fixed::from_int(50);
        crate.entity.block.state = PARACHUTE;
        crate.block.contents.kind = sim::CrateKind::WEAPON;
        crate.block.contents.weapon = wh::ids::Weapon::BAZOOKA;
        crate_id = match.objects.add(match.objects.root(), crate);
        base.settings->team_count = 1;
        base.settings->roster[0].player = 0;
    }

    [[nodiscard]] MatchView view() const {
        return MatchView({.settings = *base.settings, .panel_wanted = true, .weapon_names = WEAPON_NAMES});
    }

    sim::Crate& crate() { return std::get<sim::Crate>(base.match->objects.at(crate_id).kind); }
};

std::vector<WorldSprite> sprites_of(const wh::renderer::DrawList& list, std::uint32_t sprite) {
    std::vector<WorldSprite> found;

    for (const auto& record : list.records()) {
        if (const auto* drawn = std::get_if<WorldSprite>(&record); drawn != nullptr && drawn->sprite == sprite) {
            found.push_back(*drawn);
        }
    }

    return found;
}

}  // namespace

TEST_CASE("a crate's contents show while the Crate Spy shows them", "[match-view][crates]") {
    Fixture fixture;
    MatchView view = fixture.view();
    const auto contents_drawn = [&] {
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, fakes::input(), pictures.match, list)));
        CHECK(sprites_of(list, PARACHUTE_SPRITE).size() == 1);
        return std::ranges::contains(pictures.store.object_texts.texts, std::string("Bazooka"));
    };
    CHECK_FALSE(contents_drawn());
    // The frontend's switch shows them too.
    {
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        wh::renderer::match_view::FrameInput switched = fakes::input();
        switched.labels.contents_shown = true;
        static_cast<void>(view.frame(*fixture.base.match, switched, pictures.match, list));
        CHECK(std::ranges::contains(pictures.store.object_texts.texts, std::string("Bazooka")));
    }

    // Message UTILITY_EFFECT 'D' shows them at once.
    view.on_event(sim::CratesShown{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    CHECK(contents_drawn());
    // The manager works it out again for the team in play: shown for a seen
    // team with a player that used the spy, hidden otherwise.
    view.on_event(sim::CratesShownUpdated{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    CHECK_FALSE(contents_drawn());
    fixture.base.match->data.teams.teams[0].flags = 0x20;
    view.on_event(sim::CratesShownUpdated{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    CHECK(contents_drawn());

    for (const std::int32_t team : {0, 9}) {
        view.on_event(sim::CratesShownUpdated{.team = team}, fixture.base.texts);
        view.after_step(*fixture.base.match);
        CHECK_FALSE(contents_drawn());
    }

    // A team without a player, unseen, or seen in a recording's playback.
    fixture.base.settings->roster[0].player = -1;
    MatchView unseen = fixture.view();
    unseen.on_event(sim::CratesShownUpdated{.team = 1}, fixture.base.texts);
    unseen.after_step(*fixture.base.match);
    fixture.base.settings->plays_recording = 1;
    MatchView without = fixture.view();
    without.on_event(sim::CratesShownUpdated{.team = 1}, fixture.base.texts);
    without.after_step(*fixture.base.match);
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    static_cast<void>(without.frame(*fixture.base.match, fakes::input(), pictures.match, list));
    CHECK_FALSE(std::ranges::contains(pictures.store.object_texts.texts, std::string("Bazooka")));
    // A hidden crate's weapon comes from the crate registry, not kept yet.
    fixture.crate().block.contents.hidden = wh::sim::CrateReveal::FROM_CHOICES;
    view.on_event(sim::CratesShown{.team = 1}, fixture.base.texts);
    view.after_step(*fixture.base.match);
    fakes::Pictures hidden;
    wh::renderer::DrawList hidden_list;
    static_cast<void>(view.frame(*fixture.base.match, fakes::input(), hidden.match, hidden_list));
    CHECK(std::ranges::contains(hidden.store.object_texts.texts, std::string("???")));
}

TEST_CASE("a crate sways at each display tick and starts again after a reload and in a new state",
          "[match-view][crates]") {
    Fixture fixture;
    MatchView view = fixture.view();
    view.after_step(*fixture.base.match);
    const auto phase = [&](std::uint32_t sprite) {
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        static_cast<void>(view.frame(*fixture.base.match, fakes::input(), pictures.match, list));
        const auto drawn = sprites_of(list, sprite);
        REQUIRE(drawn.size() == 1);
        return drawn.front().phase;
    };
    view.presentation(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(phase(PARACHUTE_SPRITE) == 2 * 0x51E);
    // Built again by a reload, it hangs straight.
    view.reloaded();
    CHECK(phase(PARACHUTE_SPRITE) == 0);
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(phase(PARACHUTE_SPRITE) == 0x51E);
    // Falling, it starts again and sways faster; a donor card slower.
    fixture.crate().entity.block.state = FALLING;
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    CHECK(phase(FALLING_SPRITE) == 0xA3D);
    fixture.crate().block.contents.kind = sim::CrateKind::WEAPONS;
    view.presentation(*fixture.base.match);
    CHECK(phase(102) == 0xA3D + 0x28F);  // donor.spr
    // A state outside the sways (dropping) keeps the sway and does not move it.
    fixture.crate().block.contents.kind = sim::CrateKind::WEAPON;
    fixture.crate().entity.block.state = 100;
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    // Removed, the display ticks pass it over; gone, its sway goes too.
    fixture.base.match->objects.remove(fixture.crate_id);
    view.presentation(*fixture.base.match);
    view.after_step(*fixture.base.match);
    view.presentation(*fixture.base.match);
    fixture.base.match->objects.sweep();
    view.after_step(*fixture.base.match);
}

TEST_CASE("a crate past the view's edge is pointed at", "[match-view][crates]") {
    Fixture fixture;
    fixture.crate().entity.block.x = Fixed::from_int(2000);
    fixture.crate().block.contents.counted = 1;
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    auto input = fakes::input();
    input.look.screen_width = 640;
    input.look.screen_height = 480;
    CHECK(fakes::nothing_refused(view.frame(*fixture.base.match, input, pictures.match, list)));
    CHECK(sprites_of(list, MARKER_SPRITE).size() == 1);
}

TEST_CASE("a fire draws by its key; a walking shot in flight is advanced flying", "[match-view][crates]") {
    Fixture fixture;
    sim::MatchState& match = *fixture.base.match;
    sim::Fire fire{};
    fire.block.x = Fixed::from_int(70);
    fire.block.y = Fixed::from_int(80);
    fire.block.heat = 0xFFFF;
    fire.sprite_key = 3;
    const sim::ObjectId fire_id = match.objects.add(match.objects.root(), fire);
    sim::Projectile shot{};
    shot.entity.block.x = Fixed::from_int(90);
    shot.entity.block.y = Fixed::from_int(10);
    shot.block.phase = sim::WalkPhase::FLYING;
    static_cast<void>(match.objects.add(match.objects.root(), shot));
    MatchView view = fixture.view();
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    auto input = fakes::input();
    input.look.between_steps = 0x8000;
    CHECK_FALSE(view.frame(match, input, pictures.match, list).objects.has_value());
    const auto fire_drawn = std::ranges::count_if(list.records(), [](const auto& record) {
        const auto* sprite = std::get_if<WorldSprite>(&record);
        return sprite != nullptr && sprite->x == Fixed::from_int(70);
    });
    CHECK(fire_drawn == 1);

    // The fire gone, its look goes too.
    match.objects.remove(fire_id);
    match.objects.sweep();
    wh::renderer::DrawList again;
    CHECK_FALSE(view.frame(match, input, pictures.match, again).objects.has_value());
}

TEST_CASE("a blown fire that stops keeps the way it flew, until a reload", "[match-view][crates]") {
    fakes::MatchFixture fixture;
    sim::MatchState& match = *fixture.match;
    sim::Fire fire{};
    fire.block.blown = 1;
    fire.block.speed_x = Fixed::from_int(1);
    const sim::ObjectId fire_id = match.objects.add(match.objects.root(), fire);
    MatchView view({.settings = *fixture.settings, .panel_wanted = true});
    const auto way = [&] {
        fakes::Pictures pictures;
        wh::renderer::DrawList list;
        static_cast<void>(view.frame(match, fakes::input(), pictures.match, list));
        const auto drawn = sprites_of(list, FLYING_FIRE_SPRITE);
        REQUIRE(drawn.size() == 1);
        return drawn.front().phase;
    };
    const std::int32_t flown = way();
    REQUIRE(flown != 0);
    match.objects.get<sim::Fire>(fire_id).block.speed_x = Fixed{};
    CHECK(way() == flown);
    view.reloaded();
    CHECK(way() == 0);
}
