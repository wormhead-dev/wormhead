// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's WORMHEAD HUD: the phase and zone lines and their
// drawing.
#include <wh/renderer/match_view/hud/wormhead_hud.hh>
#include <wh/sim/state/manager.hh>
#include <wh/sim/state/realtime.hh>
#include <wh/sim/state/rules.hh>
#include <wh/sim/state/team.hh>
#include <wh/sim/state/zone.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

using wh::math::Fixed;
using wh::renderer::ImageId;
using wh::renderer::ScreenImage;
using wh::renderer::SortKey;
using wh::renderer::match_view::BoardPictures;
using wh::renderer::match_view::HudColour;
using wh::renderer::match_view::HudLook;
using wh::renderer::match_view::LineText;
using wh::renderer::match_view::TextImageError;
using wh::renderer::match_view::TextRequest;
using wh::renderer::match_view::TextResult;
using wh::renderer::match_view::WormheadHudScene;

namespace {

namespace sim = wh::sim;

struct Fixture {
    sim::MatchState match{};
    sim::ObjectId manager_id{};

    Fixture() {
        match.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;
        sim::Manager manager{};
        manager.turn.team = 1;
        manager.turn.turn_time_left_ms = 1234;
        manager_id = match.objects.add_root(manager);
        match.data.teams.team_count = 2;
        match.data.teams.teams[0].name = {'R', 'e', 'd'};
        match.data.teams.teams[1].name = {'B', 'l', 'u', 'e'};
    }

    [[nodiscard]] sim::ManagerTurnBlock& turn() { return match.objects.get<sim::Manager>(manager_id).turn; }
};

class FakePictures final : public BoardPictures {
public:
    struct Drawn {
        LineText which;
        std::string text;
        std::int32_t slot;
        std::int32_t background;
        std::int32_t border;
        std::int32_t alpha;
    };

    std::expected<TextResult, TextImageError> render(LineText text, const TextRequest& request) override {
        drawn.push_back(
            {text, std::string(request.text), request.slot, request.background, request.border, request.alpha});
        if (fail_on && *fail_on == text) {
            return std::unexpected(TextImageError::NO_FONT);
        }

        return TextResult{.image = ImageId{static_cast<std::uint32_t>(text) + 1},
                          .width = static_cast<std::int32_t>(request.text.size()) * 6,
                          .height = 10};
    }

    void restart(LineText /*text*/) override {}

    std::vector<Drawn> drawn;
    std::optional<LineText> fail_on;
};

constexpr std::int32_t TOP_MARGIN = 34;
constexpr std::int32_t LINE_GAP = 2;

}  // namespace

TEST_CASE("the phase line names the race or its winner, the hidden phases, or waiting", "[hud][wormhead]") {
    Fixture fixture;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());

    fixture.match.realtime.emplace();
    fixture.match.realtime->rule = {.mode = sim::RealtimeMode::RACE, .finish = {}};
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, true) == "Waiting for others");
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Race");
    fixture.match.realtime->winner = 1;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Winner: Red");
    fixture.match.data.teams.teams[1].name.fill(0);
    fixture.match.realtime->winner = 2;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Winner: Team 2");
    fixture.match.realtime->winner = 9;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Winner: Team 9");
    fixture.match.data.teams.teams[0].name.fill(static_cast<std::uint8_t>('A'));
    fixture.match.realtime->winner = 1;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Winner: AAAAAAAAAAAAAAAA");

    fixture.match.settings.logic_version = 0;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, true).empty());
    fixture.match.settings.logic_version = sim::WORMHEAD_LOGIC_VERSION;

    fixture.match.realtime->rule = {.mode = sim::RealtimeMode::MOVE_AIM_FIRE, .finish = {}};
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Move 1.2s");
    fixture.match.realtime->phase = static_cast<sim::HiddenPhase>(99);
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());
    fixture.match.realtime->phase = sim::HiddenPhase::MOVE;
    fixture.turn().turn_time_left_ms = -1;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Move 0.0s");

    fixture.match.realtime->phase = sim::HiddenPhase::LOOK;
    fixture.match.realtime->phase_frames = 25;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Look 1.5s");
    fixture.match.realtime->phase_frames = 25 + sim::LOOK_FRAMES;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Look 0.0s");

    fixture.match.realtime->phase = sim::HiddenPhase::AIM;
    fixture.turn().turn_time_left_ms = 500;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Aim 0.5s");
    fixture.match.realtime->phase = sim::HiddenPhase::FIRE;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Fire");

    fixture.match.realtime->rule = {.mode = sim::RealtimeMode::HIDDEN_MOVE, .finish = {}};
    fixture.match.realtime->phase = sim::HiddenPhase::MOVE;
    fixture.turn().turn_time_left_ms = 2000;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false) == "Move 2.0s");
    fixture.turn().team = 0;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());
    fixture.turn().team = 1;
    fixture.turn().cursors.placing_worms = 1;
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());
    fixture.turn().cursors.placing_worms = 0;
    fixture.match.objects.remove(fixture.manager_id);
    CHECK(wh::renderer::match_view::wormhead_phase_text(fixture.match, false).empty());
}

TEST_CASE("the zone line warns of the next closure or rise, and says when the zone is final", "[hud][wormhead]") {
    Fixture fixture;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match).empty());
    fixture.match.zone.emplace();
    fixture.match.zone->rule = sim::ZoneRule{
        .first_turn = 10, .every = 3, .steps = 5, .final_percent = 25, .water_turn = 16, .water_pixels = 20};
    fixture.match.zone->whole = {.left = 0, .right = 400};
    fixture.match.zone->target = {.left = 100, .right = 200};
    fixture.match.zone->turns = 5;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Zone closes in 5 turns");
    fixture.match.zone->turns = 9;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Zone closes in 1 turn");
    fixture.match.zone->turns = 10;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Zone closes now");
    fixture.match.zone->closed = 5;
    fixture.match.zone->turns = 15;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Water rises in 1 turn");
    fixture.match.zone->turns = 16;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Water rises now");
    fixture.match.zone->rule.water_turn = 0;
    fixture.match.zone->turns = 20;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match) == "Zone final");
    fixture.match.settings.logic_version = 0;
    CHECK(wh::renderer::match_view::wormhead_zone_text(fixture.match).empty());
}

TEST_CASE("the WORMHEAD HUD scene reads the look and the waiting flag", "[hud][wormhead]") {
    Fixture fixture;
    fixture.match.realtime.emplace();
    fixture.match.realtime->rule = {.mode = sim::RealtimeMode::MOVE_AIM_FIRE, .finish = {}};
    const HudLook look{.palette = {100, 101, 102, 103, 104, 105, 106, 107, 108, 109, 110},
                       .view_width = 640,
                       .view_height = 400,
                       .last_view_height = 380};
    const WormheadHudScene scene = wh::renderer::match_view::wormhead_hud_scene(fixture.match, look, true);
    CHECK(scene.phase == "Waiting for others");
    CHECK(scene.zone.empty());
    CHECK(scene.screen_width == 640);
    CHECK(scene.screen_height == 380);
    CHECK(scene.background == look.palette[static_cast<std::size_t>(HudColour::BACKGROUND)]);
    CHECK(scene.border == look.palette[static_cast<std::size_t>(HudColour::TEXT_BORDER)]);

    HudLook no_height = look;
    no_height.last_view_height = 0;
    CHECK(wh::renderer::match_view::wormhead_hud_scene(fixture.match, no_height, false).screen_height == 400);
}

TEST_CASE("the WORMHEAD HUD draws its two lines centred under the board, skipping empty ones", "[hud][wormhead]") {
    FakePictures pictures;
    wh::renderer::DrawList list;
    const WormheadHudScene scene{.phase = "Move 1.2s",
                                 .zone = "Zone closes in 1 turn",
                                 .screen_width = 640,
                                 .screen_height = 400,
                                 .background = 3,
                                 .border = 4};
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud(scene, pictures, list).has_value());
    REQUIRE(list.records().size() == 2);
    REQUIRE(pictures.drawn.size() == 2);
    CHECK(pictures.drawn[0].which == LineText::WORMHEAD_PHASE);
    CHECK(pictures.drawn[0].text == "Move 1.2s");
    CHECK(pictures.drawn[0].slot == 0);
    CHECK(pictures.drawn[0].background == 3);
    CHECK(pictures.drawn[0].border == 4);
    CHECK(pictures.drawn[0].alpha == 0x10000);
    CHECK(pictures.drawn[1].which == LineText::WORMHEAD_ZONE);
    const std::int32_t first_y = -200 + TOP_MARGIN + 5;
    CHECK(std::get<ScreenImage>(list.records()[0]) ==
          ScreenImage{.key = SortKey{0},
                      .x = Fixed::from_int(-(static_cast<std::int32_t>(scene.phase.size()) * 6) / 2),
                      .y = Fixed::from_int(first_y),
                      .image = ImageId{static_cast<std::uint32_t>(LineText::WORMHEAD_PHASE) + 1},
                      .source_top = 0,
                      .source_right = static_cast<std::int32_t>(scene.phase.size()) * 6,
                      .source_bottom = 10,
                      .blit_flags = 0});
    const std::int32_t zone_y = first_y + 10 + LINE_GAP;
    CHECK(std::get<ScreenImage>(list.records()[1]).y == Fixed::from_int(zone_y));

    FakePictures only_zone;
    wh::renderer::DrawList one;
    WormheadHudScene zone_only = scene;
    zone_only.phase.clear();
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud(zone_only, only_zone, one).has_value());
    CHECK(only_zone.drawn.size() == 1);
    CHECK(only_zone.drawn[0].which == LineText::WORMHEAD_ZONE);

    FakePictures none;
    wh::renderer::DrawList empty;
    REQUIRE(wh::renderer::match_view::draw_wormhead_hud({}, none, empty).has_value());
    CHECK(none.drawn.empty());
    CHECK(empty.records().empty());
}

TEST_CASE("a refused WORMHEAD HUD line stops the HUD", "[hud][wormhead]") {
    FakePictures phase;
    phase.fail_on = LineText::WORMHEAD_PHASE;
    wh::renderer::DrawList list;
    const WormheadHudScene scene{.phase = "Move 1.2s", .zone = "Zone final", .screen_height = 400};
    CHECK(wh::renderer::match_view::draw_wormhead_hud(scene, phase, list) == std::unexpected(TextImageError::NO_FONT));
    CHECK(list.records().empty());

    FakePictures zone;
    zone.fail_on = LineText::WORMHEAD_ZONE;
    wh::renderer::DrawList partial;
    CHECK(wh::renderer::match_view::draw_wormhead_hud(scene, zone, partial) ==
          std::unexpected(TextImageError::NO_FONT));
    CHECK(zone.drawn.size() == 2);
    CHECK(partial.records().size() == 1);
}
