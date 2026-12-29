// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::MatchView: a wh-sim match's HUD drawn in the
// manager's message-3 order, with the slides, board lines, clock box and bars
// it keeps.
#include <wh/renderer/art/land_art.hh>
#include <wh/renderer/match_view/match_view.hh>
#include <wh/renderer/match_view/world/land_view.hh>
#include <wh/sim/state/rules.hh>

#include <support/match_view_fakes.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::FrameRefusals;
using wh::renderer::match_view::LineText;
using wh::renderer::match_view::MatchView;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TimerText;

namespace {

namespace sim = wh::sim;
namespace fakes = wh::renderer::match_view::testing;

MatchView view_of(const fakes::MatchFixture& fixture) {
    return MatchView({.settings = *fixture.settings, .panel_wanted = true});
}

std::vector<ImageId> images_of(const wh::renderer::DrawList& list) {
    std::vector<ImageId> images;

    for (const auto& record : list.records()) {
        if (const auto* image = std::get_if<ScreenImage>(&record)) {
            images.push_back(image->image);
        }
    }

    return images;
}

// A 32 pixel square land of colour 3, solid all over but for the collision
// mask's pixels 16 to 23 of row 12, with colour 9 at (10, 12).
wh::renderer::LandArt chip_land() {
    constexpr std::uint16_t SIDE = 32;
    const auto image = [](std::uint8_t bits, std::uint16_t stride, std::uint8_t fill) {
        wh::assets::Image made;
        made.bits_per_pixel = bits;
        made.width = SIDE;
        made.height = SIDE;
        made.stride = stride;
        made.pixels.assign((static_cast<std::size_t>(stride) * SIDE) + wh::assets::IMAGE_SLACK, fill);
        return made;
    };
    wh::renderer::LandArt art;
    art.land.art = image(8, SIDE, 3);
    art.land.art.pixels.at((12 * SIDE) + 10) = 9;
    wh::assets::Image collision = image(1, 4, 0xFF);
    collision.pixels.at((12 * 4) + 2) = 0;
    art.land.collision = std::move(collision);
    art.land.mask = image(1, 4, 0xFF);
    return art;
}

}  // namespace

TEST_CASE(
    "a chip of the landscape takes the land's colour where its try found it, flies at message PRESENTATION and draws "
    "after the sprite pool",
    "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    auto& objects = fixture.match->objects;
    sim::EventListener fires{};
    fires.keys = {.first = 0, .second = 0x17};
    static_cast<void>(objects.add(objects.root(), fires));
    fixture.match->data.frame.water_level = 1000;
    fixture.match->world.water.gravity = 0;
    auto whole = std::make_unique<sim::MatchState>();
    whole->landscape.clip_right = 32;
    whole->landscape.clip_bottom = 32;
    const wh::renderer::match_view::LandView land(chip_land(), *whole);
    // One from inside the land, then one past each side of its collision
    // mask and one on a clear pixel inside it; all found their pixel at
    // (10, 12), flying five pixels a step down.
    constexpr std::array<std::array<std::int32_t, 2>, 6> STARTS{
        {{10, 12}, {-5, 12}, {40, 12}, {10, -5}, {10, 40}, {20, 12}}};

    for (const auto& [x, y] : STARTS) {
        view.throw_chip(sim::ChipThrown{.x = wh::math::Fixed::from_int(x),
                                        .y = wh::math::Fixed::from_int(y),
                                        .first_draw = 0x8000,
                                        .second_draw = 0x8000,
                                        .pixel_x = 10,
                                        .pixel_y = 12},
                        land);
    }

    REQUIRE(view.chips().pixels().size() == STARTS.size());
    CHECK(view.chips().pixels()[0].colour == 9);
    CHECK(view.chips().pixels()[0].inside_land == 1);

    for (std::size_t outside = 1; outside < STARTS.size(); ++outside) {
        CHECK(view.chips().pixels()[outside].inside_land == 0);
    }

    view.on_event(sim::SparkThrown{}, fixture.texts);

    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    // The chips' dots close the list, after the sprite pool's last sprite.
    const auto& records = list.records();
    std::size_t dots = 0;
    while (dots < records.size() &&
           std::holds_alternative<wh::renderer::OutlinedDot>(records[records.size() - 1 - dots])) {
        ++dots;
    }

    CHECK(dots == STARTS.size());
    REQUIRE(records.size() > dots);
    CHECK(std::holds_alternative<WorldSprite>(records[records.size() - 1 - dots]));
    const auto* first = std::get_if<wh::renderer::OutlinedDot>(&records[records.size() - dots]);
    REQUIRE(first != nullptr);
    CHECK(first->fill_colour == 9);

    view.presentation(*fixture.match);
    CHECK(view.chips().pixels()[0].y == wh::math::Fixed::from_int(17));
}

TEST_CASE("without a manager nothing is drawn, but the HUD still slides", "[match-view]") {
    const fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fakes::Pictures pictures;
    const sim::MatchState empty;
    wh::renderer::DrawList list;
    view.slide(empty, {.speed = 0x10000});
    CHECK(view.slides().panel == 43690);
    CHECK(fakes::nothing_refused(view.frame(empty, fakes::input(), pictures.match, list)));
    CHECK(list.records().empty());
    CHECK(view.slides().panel == 43690);  // the frame slides nothing
}

TEST_CASE("the HUD draws the clock, the board and the panel in the manager's order", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fixture.match->transient.lines.state = wh::sim::LineState::HOLDING;
    view.on_event(sim::LineQueued{.line = {.kind = 1}, .text = {.id = 7}, .slot = 0}, fixture.texts);
    view.on_event(sim::RoundOver{}, fixture.texts);  // not the view's
    CHECK(view.board_lines()[0].text == "line 7");

    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, fakes::input(), pictures.match, list)));
    const std::vector<ImageId> images = images_of(list);
    REQUIRE(images.size() >= 3);
    CHECK(images.front() == ImageId{fakes::TIMER_IDS + static_cast<std::uint32_t>(TimerText::CLOCK)});
    CHECK(images[1] == ImageId{fakes::BOARD_IDS + static_cast<std::uint32_t>(LineText::BOARD)});
    CHECK(images[2] == ImageId{fakes::NAME_IDS + 1});
    CHECK(pictures.board.texts.front() == "line 7");
    CHECK(pictures.panel.names.front() == "Red");
}

TEST_CASE("a front end's own HUD leaves the clock, the board and the panel undrawn, worked out as ever",
          "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fixture.match->transient.lines.state = wh::sim::LineState::HOLDING;
    view.on_event(sim::LineQueued{.line = {.kind = 1}, .text = {.id = 7}, .slot = 0}, fixture.texts);
    CHECK(view.hud_scenes().board.text.empty());

    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.wa_hud_hidden = true;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, input, pictures.match, list)));

    for (const ImageId image : images_of(list)) {
        CHECK(image != ImageId{fakes::TIMER_IDS + static_cast<std::uint32_t>(TimerText::CLOCK)});
        CHECK(image != ImageId{fakes::BOARD_IDS + static_cast<std::uint32_t>(LineText::BOARD)});
        CHECK(image != ImageId{fakes::NAME_IDS + 1});
    }

    // Their pictures are drawn all the same, and the scenes kept.
    CHECK(pictures.board.texts.front() == "line 7");
    CHECK(pictures.panel.names.front() == "Red");
    CHECK(view.hud_scenes().board.showing);
    CHECK(view.hud_scenes().board.text == "line 7");
    CHECK(view.hud_scenes().team_panel.teams[0].name == "Red");
    CHECK(view.hud_scenes().turn_timer.screen_width == 640);
}

TEST_CASE("a frame shows WORMHEAD's own line only when it is handed the words", "[match-view]") {
    constexpr ImageId PHASE{fakes::BOARD_IDS + static_cast<std::uint32_t>(LineText::WORMHEAD_PHASE)};
    fakes::MatchFixture fixture;
    fixture.match->settings.logic_version = wh::sim::WORMHEAD_LOGIC_VERSION;
    MatchView view = view_of(fixture);
    fakes::Pictures pictures;
    wh::renderer::DrawList ordinary;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, fakes::input(), pictures.match, ordinary)));
    CHECK_FALSE(std::ranges::contains(images_of(ordinary), PHASE));
    CHECK(pictures.board.texts.empty());
    CHECK(view.hud_scenes().wormhead.phase.empty());

    wh::renderer::match_view::FrameInput input = fakes::input();
    input.wormhead_phase = "Recording: 5s";
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, input, pictures.match, list)));
    CHECK(std::ranges::contains(images_of(list), PHASE));
    CHECK(pictures.board.texts == std::vector<std::string>{"Recording: 5s"});
    CHECK(view.hud_scenes().wormhead.phase == "Recording: 5s");

    // A front end's own HUD shows it from the scene.
    input.wa_hud_hidden = true;
    wh::renderer::DrawList without;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, input, pictures.match, without)));
    CHECK_FALSE(std::ranges::contains(images_of(without), PHASE));
    CHECK(view.hud_scenes().wormhead.phase == "Recording: 5s");
}

TEST_CASE("a match without WORMHEAD's rules shows none of its lines, whatever words it is handed", "[match-view]") {
    constexpr std::int32_t NEWEST_WA_VERSION = 500;
    fakes::MatchFixture fixture;
    fixture.match->settings.logic_version = NEWEST_WA_VERSION;
    fakes::Pictures pictures;
    MatchView plain = view_of(fixture);
    wh::renderer::DrawList ordinary;
    CHECK(fakes::nothing_refused(plain.frame(*fixture.match, fakes::input(), pictures.match, ordinary)));

    MatchView asked = view_of(fixture);
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.wormhead_phase = "Recording: 5s";
    wh::renderer::DrawList list;
    CHECK(fakes::nothing_refused(asked.frame(*fixture.match, input, pictures.match, list)));
    CHECK(std::ranges::equal(list.records(), ordinary.records()));
    CHECK(pictures.board.texts.empty());
    CHECK(asked.hud_scenes().wormhead.phase.empty());
}

TEST_CASE("WORMHEAD's own line refused is told with the frame's other refusals", "[match-view]") {
    fakes::MatchFixture fixture;
    fixture.match->settings.logic_version = wh::sim::WORMHEAD_LOGIC_VERSION;
    MatchView view = view_of(fixture);
    fakes::Pictures pictures;
    pictures.board.fail = true;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.wormhead_phase = "Recording";
    wh::renderer::DrawList list;
    CHECK(view.frame(*fixture.match, input, pictures.match, list).wormhead_hud == TextImageError::NO_FONT);
}

TEST_CASE("a line the board takes in a step restarts its picture at the next frame", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    fixture.match->transient.lines.state = wh::sim::LineState::FADING_IN;
    fixture.match->transient.lines.fade = 0;
    // Not on an undrawn match.
    view.after_step(*fixture.match);
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    CHECK(pictures.board.restarts.empty());
    fixture.match->setup.has_display = true;
    view.after_step(*fixture.match);
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    CHECK(pictures.board.restarts == std::vector<LineText>{LineText::BOARD});
    // Once: the next frame, and a step that has faded the line in further,
    // leave the picture as it is.
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    fixture.match->transient.lines.fade = 19660;
    view.after_step(*fixture.match);
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    fixture.match->transient.lines.state = wh::sim::LineState::HOLDING;
    fixture.match->transient.lines.fade = 0;
    view.after_step(*fixture.match);
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    CHECK(pictures.board.restarts.size() == 1);
}

TEST_CASE("embers and smoke join the effects and the pool, move at message PRESENTATION and draw at their listeners",
          "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    auto& objects = fixture.match->objects;
    sim::EventListener effects{};
    effects.keys = {.first = 0, .second = 0x18};
    sim::EventListener fires{};
    fires.keys = {.first = 0, .second = 0x17};
    static_cast<void>(objects.add(objects.root(), effects));
    static_cast<void>(objects.add(objects.root(), fires));
    fixture.match->data.frame.water_level = 1000;  // the embers fly above it

    view.on_event(sim::EmbersThrown{.count = 30, .scale = 0x10000, .secondary_random = 1}, fixture.texts);
    CHECK(view.effects().embers() == 24);
    view.on_event(sim::SmokeThrown{.kind = wh::sim::BlastKind::PLAIN, .size = 40, .secondary_random = 1, .word = 2},
                  fixture.texts);
    CHECK(view.effects().puffs() == 14);
    REQUIRE(view.sprites().sprites().size() == 3);

    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    std::vector<std::uint32_t> drawn;

    for (const auto& record : list.records()) {
        if (const auto* sprite = std::get_if<WorldSprite>(&record)) {
            drawn.push_back(sprite->sprite);
        }
    }

    // The embers and puffs at the effects' listener, the pool's three after
    // the fires' listener.
    REQUIRE(drawn.size() == 24 + 14 + 3);
    CHECK(drawn[24] == 610U);
    CHECK(std::vector<std::uint32_t>(drawn.end() - 3, drawn.end()) == std::vector<std::uint32_t>{601, 605, 598});

    view.presentation(*fixture.match);
    CHECK(view.sprites().sprites()[0].frame == 6553);
    CHECK(view.effects().embers() <= 24);

    // A hit worm's particles join the pool too.
    view.on_event(sim::ParticlesShed{.hit = 40, .spread = 1, .match_random = 1}, fixture.texts);
    CHECK(view.sprites().sprites().size() == 3 + 3);
    // So does a walking worm's dust.
    view.on_event(sim::DustPuffed{.rate = 0x8000}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 0x1FBU);
    // And a hard landing's.
    view.on_event(sim::ImpactPuffed{}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 118U);
    // And a rain's shot's.
    view.on_event(sim::RainPuffed{}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 600U);
    // And a placed worm's sparkle.
    view.on_event(sim::PlacementSparkled{}, fixture.texts);
    CHECK(view.sprites().sprites().back().key == wh::renderer::SortKey{0x80000});
    // And the Kamikaze's flame and a strike's puff.
    view.on_event(sim::FlameSparked{}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 0x50U);
    view.on_event(sim::StrikePuffed{.sprite = 81}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 81U);
    // And a placed target's sparkle.
    view.on_event(sim::TargetSparkled{.colour = 1}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 9U);
    // A shot's smoke and spark join the pool; its bubble the effects, at or
    // below the water.
    view.on_event(sim::TrailLeft{.sprite = 0x83}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 0x83U);
    view.on_event(sim::SparkThrown{}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 0x50U);
    // A gun's spent case too.
    view.on_event(sim::CaseEjected{}, fixture.texts);
    CHECK(view.sprites().sprites().back().sprite == 115U);
    const auto bubbles = view.effects().bubbles();
    view.on_event(sim::TrailLeft{.bubble = true, .y = wh::math::Fixed::from_int(10), .water_line = 5}, fixture.texts);
    CHECK(view.effects().bubbles() == bubbles + 1);
    view.on_event(sim::TrailLeft{.bubble = true, .y = wh::math::Fixed::from_int(10), .water_line = 50}, fixture.texts);
    CHECK(view.effects().bubbles() == bubbles + 1);
    // A sunk object's bubble too.
    view.on_event(sim::BubbleReleased{.y = wh::math::Fixed::from_int(10), .water_line = 5}, fixture.texts);
    CHECK(view.effects().bubbles() == bubbles + 2);
}

TEST_CASE("without event listeners the sprite pool draws after the manager's children", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    view.on_event(sim::SmokeThrown{.kind = wh::sim::BlastKind::SHOTGUN, .size = 10}, fixture.texts);
    fakes::Pictures pictures;
    wh::renderer::DrawList list;
    static_cast<void>(view.frame(*fixture.match, fakes::input(), pictures.match, list));
    const auto* last = std::get_if<WorldSprite>(&list.records().back());
    REQUIRE(last != nullptr);
    CHECK(last->sprite == 116U);
}

TEST_CASE("a drowned worm's figure rises among the effects in its own picture, forgotten as it goes", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view({.settings = *fixture.settings, .large_text = true});
    auto& objects = fixture.match->objects;
    sim::EventListener effects{};
    effects.keys = {.first = 0, .second = 0x18};
    static_cast<void>(objects.add(objects.root(), effects));
    fixture.match->data.frame.water_level = 100;
    view.on_event(sim::DamageFigureRises{.x = wh::math::Fixed::from_int(50),
                                         .y = wh::math::Fixed::from_int(300),
                                         .text = {'4', '2'},
                                         .colour = 3,
                                         .handle = 2},
                  fixture.texts);
    // A colour past the style's slots makes none.
    view.on_event(sim::DamageFigureRises{.colour = 10}, fixture.texts);
    REQUIRE(view.effects().effects().size() == 1);
    // A bubble rises beside it, and is no picture of its own.
    view.on_event(
        sim::BubbleReleased{.x = wh::math::Fixed::from_int(60), .y = wh::math::Fixed::from_int(300), .water_line = 100},
        fixture.texts);
    fakes::Pictures pictures;
    const auto images = [&] {
        wh::renderer::DrawList list;
        const FrameRefusals refusals = view.frame(*fixture.match, fakes::input(), pictures.match, list);
        std::vector<wh::renderer::WorldImage> found;
        for (const auto& record : list.records()) {
            if (const auto* image = std::get_if<wh::renderer::WorldImage>(&record)) {
                found.push_back(*image);
            }
        }

        return std::pair{refusals, found};
    };
    const auto [drawn, found] = images();
    CHECK_FALSE(drawn.popups.has_value());
    REQUIRE(found.size() == 1);
    CHECK(found[0].key == wh::renderer::SortKey{0x150003});
    CHECK(found[0].x == wh::math::Fixed::from_int(50));
    CHECK(found[0].image == ImageId{fakes::POPUP_ID});
    // In the larger text: style 2's slot 3 is font 20, of face 2 and slot 3.
    CHECK(pictures.popups.faces.at(0) == 2);
    CHECK(pictures.popups.pictures.at(0).texts == std::vector<std::string>{"42"});
    CHECK(pictures.popups.pictures.at(0).slots == std::vector<std::int32_t>{3});
    // Its picture's refusal is told.
    pictures.popups.pictures.at(0).fail = true;
    CHECK(images().first.popups == TextImageError::NO_FONT);

    // Risen to the water it goes, and its picture is forgotten.
    for (int tick = 0; tick < 1000 && !view.effects().effects().empty(); ++tick) {
        view.presentation(*fixture.match);
    }

    REQUIRE(view.effects().effects().empty());
    CHECK(images().second.empty());
    CHECK(pictures.popups.forgotten == std::vector<std::uint32_t>{0});
}

TEST_CASE("an ember falling into the water asks for its sizzle, taken once", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    auto& objects = fixture.match->objects;
    sim::EventListener effects{};
    effects.keys = {.first = 0, .second = 0x18};
    static_cast<void>(objects.add(objects.root(), effects));
    // The embers fly up from the water's line and fall back into it.
    fixture.match->data.frame.water_level = 0;
    fixture.match->world.water.gravity = 0x10000;
    CHECK(view.take_sounds().empty());
    view.on_event(sim::EmbersThrown{.count = 30, .scale = 0x10000, .secondary_random = 1}, fixture.texts);
    std::vector<sim::SoundQueued> asked;
    for (int tick = 0; tick < 200 && asked.empty(); ++tick) {
        view.presentation(*fixture.match);
        asked = view.take_sounds();
    }

    REQUIRE_FALSE(asked.empty());
    CHECK(asked.front().sound == wh::ids::Sound{wh::ids::EffectSample::SIZZLE});
    CHECK(asked.front().priority == 1);
    CHECK(asked.front().pitch.raw() == 0x20000);
    CHECK(asked.front().volume.raw() == 0x10000);
    CHECK(asked.front().source.from == sim::Heard::POINT);
    CHECK(view.take_sounds().empty());
}

TEST_CASE("each part's refusal is reported and the rest of the frame drawn", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fixture.match->transient.lines.state = wh::sim::LineState::HOLDING;
    fixture.match->transient.sync.replaying = 1;  // the replay clock slides in
    fakes::Pictures pictures;
    pictures.timer.fail = true;
    pictures.board.fail = true;
    pictures.panel.fail = true;
    view.on_event(sim::LineQueued{.line = {.kind = 1}, .slot = 20}, fixture.texts);
    view.on_event(sim::LineQueued{.line = {.kind = 99}, .slot = 0}, fixture.texts);
    wh::renderer::DrawList list;
    view.slide(*fixture.match, {.speed = 0x10000});
    const FrameRefusals refusals = view.frame(*fixture.match, fakes::input(), pictures.match, list);
    CHECK(refusals.turn_timer == TextImageError::NO_FONT);
    CHECK(refusals.board == TextImageError::NO_FONT);
    CHECK(refusals.replay_clock == TextImageError::NO_FONT);
    CHECK(refusals.team_panel.has_value());
    CHECK(refusals.board_line == wh::renderer::match_view::BoardLineError::SLOT_OUTSIDE);  // the first
    CHECK(pictures.panel.names.size() == 1);
    // The line's refusal is told once.
    pictures.timer.fail = false;
    pictures.board.fail = false;
    pictures.panel.fail = false;
    CHECK(fakes::nothing_refused(view.frame(*fixture.match, fakes::input(), pictures.match, list)));
}

TEST_CASE("after a step the panel's kept-out slide moves", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    // A walking shot flew below the water during the step.
    view.on_event(wh::sim::PanelKeptOut{}, fixture.texts);
    view.after_step(*fixture.match);
    CHECK(view.slides().panel_out == 0x10000 - 0xCCC);
    view.after_step(*fixture.match);
    CHECK(view.slides().panel_out == 0x10000);
}

TEST_CASE("a fire's puffs join the effects while fewer than 48 drift", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    view.on_event(sim::FireSmoked{.kind = sim::FireSmoke::STEAM, .count = 40, .secondary_random = 1}, fixture.texts);
    CHECK(view.effects().puffs() == 40);
    view.on_event(sim::FireSmoked{.count = 12, .secondary_random = 2}, fixture.texts);
    CHECK(view.effects().puffs() == 48);
}

TEST_CASE("the weapon panel the frontend gives is drawn after the team panel, in the look's view", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    fakes::Pictures pictures;
    constexpr ImageId PANEL_IMAGE{77};
    wh::renderer::match_view::FrameInput input = fakes::input();
    wh::renderer::DrawList without;
    static_cast<void>(view.frame(*fixture.match, input, pictures.match, without));
    const std::vector<ImageId> before = images_of(without);
    CHECK(std::ranges::find(before, PANEL_IMAGE) == before.end());
    // Slid all the way in: in the middle of the 640 by 400 view, 12 pixels
    // left and 24 up.
    input.weapon_panel =
        wh::renderer::match_view::WeaponPanelScene{.slide = 0x10000, .width = 177, .height = 101, .image = PANEL_IMAGE};
    wh::renderer::DrawList list;
    static_cast<void>(view.frame(*fixture.match, input, pictures.match, list));
    const auto& records = list.records();
    const auto drawn = std::ranges::find_if(records, [&](const auto& record) {
        const auto* image = std::get_if<ScreenImage>(&record);
        return image != nullptr && image->image == PANEL_IMAGE;
    });
    REQUIRE(drawn != records.end());
    const auto& panel = std::get<ScreenImage>(*drawn);
    CHECK(panel.x.raw() == (320 - 88 - 12) * 0x10000);
    CHECK(panel.y.raw() == (200 - 50 - 24) * 0x10000);
    CHECK(records.size() == without.records().size() + 1);
}

TEST_CASE("a dud mine's ten puffs join the effects", "[match-view]") {
    fakes::MatchFixture fixture;
    MatchView view = view_of(fixture);
    view.on_event(sim::DudSmoked{.secondary_random = 3}, fixture.texts);
    CHECK(view.effects().puffs() == 10);
}

TEST_CASE("reset_picture_caches invalidates cached HUD and worm icon box surfaces for a cloned view", "[match-view]") {
    fakes::MatchFixture fixture;
    sim::MatchState& match = *fixture.match;
    auto& manager = std::get<sim::Manager>(match.objects.at(match.objects.root()).kind);
    manager.turn.last_team = 1;
    manager.turn.timer_shown = 0x10000;
    manager.turn.timer_target = 0x10000;

    sim::Team team{};
    team.block.team = 1;
    team.block.player = 0;
    team.block.has_turn = 1;
    team.block.speech_bank = 2;
    static_cast<void>(match.objects.add(match.objects.root(), team));
    match.data.teams.teams[0].flags = 0x04;
    fixture.settings->team_count = 1;
    fixture.settings->roster[0].player = 0;
    fixture.settings->roster[0].name = {'R', 'e', 'd'};

    sim::Worm worm{};
    worm.entity.block.x = wh::math::Fixed::from_int(40);
    worm.entity.block.y = wh::math::Fixed::from_int(50);
    worm.entity.block.state = 101;
    worm.block.team = 1;
    worm.block.slot = 1;
    worm.block.facing = 1;
    worm.block.active = 1;
    worm.shown.icon_weapon = wh::ids::Weapon::BAZOOKA;
    sim::write_target(worm.shown, sim::ShownValue::ICON_POP, worm.shown.icon_pop, wh::math::Fixed::ONE_RAW);
    static_cast<void>(match.objects.add(match.objects.root(), worm));

    const std::vector<std::uint8_t> icon_pixels(std::size_t{32} * 32, 5);
    const wh::renderer::ImageView icon{.width = 32, .height = 32, .stride = 32, .pixels = icon_pixels};
    const std::array<std::optional<wh::renderer::ImageView>, 2> weapon_icons{std::nullopt, icon};

    MatchView original = view_of(fixture);
    original.after_step(match);
    original.presentation(match);
    original.slide(match, {.speed = 0x10000});

    fakes::Pictures first;
    first.match.strip_icons.at(2) = icon;
    first.match.weapon_icons = weapon_icons;
    wh::renderer::DrawList first_list;
    wh::renderer::match_view::FrameInput input = fakes::input();
    input.look.palette[2] = 9;
    input.look.palette[7] = 11;
    input.look.palette[8] = 12;
    input.look.palette[9] = 13;
    CHECK(fakes::nothing_refused(original.frame(match, input, first.match, first_list)));

    const auto any_nonzero = [](const wh::renderer::IndexedSurface& surface) {
        return std::ranges::any_of(surface.pixels(), [](std::uint8_t pixel) { return pixel != 0; });
    };
    REQUIRE(any_nonzero(first.timer.box()));
    REQUIRE(any_nonzero(first.panel.bar(1)));
    REQUIRE(any_nonzero(first.teams.strip()));
    REQUIRE(any_nonzero(first.store.worm_texts.box));

    // A clone drawn into fresh zeroed surfaces redraws all four caches after
    // reset_picture_caches().
    MatchView cloned(original);
    cloned.reset_picture_caches();
    fakes::Pictures fresh;
    fresh.match.strip_icons.at(2) = icon;
    fresh.match.weapon_icons = weapon_icons;
    wh::renderer::DrawList fresh_list;
    CHECK(fakes::nothing_refused(cloned.frame(match, input, fresh.match, fresh_list)));
    CHECK(any_nonzero(fresh.timer.box()));
    CHECK(any_nonzero(fresh.panel.bar(1)));
    CHECK(any_nonzero(fresh.teams.strip()));
    CHECK(any_nonzero(fresh.store.worm_texts.box));
}
