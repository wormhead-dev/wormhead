// SPDX-License-Identifier: GPL-3.0-or-later
// The Blow Torch (worm_blow_torch.cc): its launch, state BLOW_TORCH's
// entry, frame and leaving.
#include <weapons/launch.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_blow_torch.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::put_word;
using wh::sim::testing::px;
using wh::sim::testing::solid_at;

namespace {

constexpr auto TORCH = static_cast<std::size_t>(Weapon::BLOW_TORCH);
constexpr std::int32_t TORCH_GLYPH = 140;
// The aim that keeps the tunnel level (the torch's aim is a third of it
// about the level).
constexpr std::int32_t LEVEL_AIM = 0x8000;

// Worm 1 of team 1 at pixel (20, 100) of an empty landscape 64 x 128, with
// the Blow Torch in hand: 15 damage, a push of 30 tenths at 45 degrees and
// a burn of 5000 ms; the torch's cut shapes are each one pixel, 10 * (type -
// 5) pixels above their hotspot.
class Torch : public TestWorld {
public:
    Torch() : TestWorld({1, 1}) {
        for (auto& timing : state.setup.glyphs) {
            timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
        }

        WeaponDef& weapon = state.setup.weapons[TORCH];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::BLOW_TORCH);
        weapon.options = 15;
        weapon.parameter = 30;
        put_word(weapon, 0x40, 45);
        put_word(weapon, 0x44, 5000);

        for (std::size_t type = 6; type <= 11; ++type) {
            CollisionShape cut;
            cut.mask = testing::empty_mask(1, 1);
            testing::fill(cut.mask, 0, 0, 1, 1);
            cut.hot_y = 10 * (static_cast<std::int32_t>(type) - 5);
            state.setup.landscape_cuts[type] = cut;
        }

        state.landscape.mask = testing::empty_mask(64, 128);
        state.landscape.clip_right = 64;
        state.landscape.clip_bottom = 128;
        place_worm(1, 1, 20, 100);
        Worm& torcher = worm(1, 1);
        torcher.block.weapon = TORCH;
        torcher.block.facing = 1;
        torcher.block.aim_angle = LEVEL_AIM;
    }

    Worm& torcher() { return worm(1, 1); }

    EntityBlock& body() { return worm(1, 1).entity.block; }

    template <typename F>
    void as_worm(const F& f) {
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(torcher(), delivery); });
    }

    void enter() {
        as_worm([](Worm& worm, MatchDelivery& delivery) { set_state(worm, WormState::BLOW_TORCH, delivery); });
    }

    void tick() {
        as_worm([](Worm& worm, MatchDelivery& delivery) { tick_blow_torch(worm, delivery); });
    }

    // The cut that landed on column x: its type, from the pixel it cleared.
    std::int32_t cut_type(std::int32_t x, std::int32_t y) {
        for (std::int32_t row = 0; row < 128; ++row) {
            if (!solid_at(state, x, row)) {
                return (y - row + 5) / 10 + 5;
            }
        }

        return 0;
    }
};

}  // namespace

TEST_CASE("the Blow Torch's shot puts the worm in state BLOW_TORCH", "[blow torch]") {
    Torch field;
    field.as_worm([&field](Worm&, MatchDelivery& delivery) {
        launch_shot(delivery, field.state.setup.weapons[TORCH], LaunchParams{});
    });
    CHECK(state_of(field.torcher()) == WormState::BLOW_TORCH);
    CHECK(field.state.unported.parts.empty());
}

TEST_CASE("the torch starts on whole pixels, counts its use and burns for the weapon's time", "[blow torch]") {
    for (const std::int32_t version : {217, 216}) {
        INFO("logic version " << version);
        Torch field;
        field.state.settings.logic_version = version;
        field.body().x = Fixed::from_raw(px(20).raw() + 0x8000);
        field.body().y = Fixed::from_raw(px(100).raw() + 0x4000);
        field.torcher().block.walk_cycle = 5;
        field.torcher().block.walk_phase = 7;
        field.record(1, 1).turn_seconds = 10;
        field.record(1, 1).teleports = 1;
        field.enter();
        const WormBlock& block = field.torcher().block;
        CHECK(field.body().x == px(20));
        CHECK(field.body().y == px(100));
        CHECK(block.walk_start_x == px(20).raw());
        CHECK(block.walk_cycle == 0);
        CHECK(block.walk_phase == 0u);
        CHECK(block.tool_ms == 5000);
        CHECK(field.torcher().animation.glyph == TORCH_GLYPH);
        CHECK(field.body().settle_hold == (version >= 217 ? -1 : 1));
        CHECK(field.record(1, 1).turn_seconds == 13);
        CHECK(field.record(1, 1).teleports == 6);
    }
}

TEST_CASE("each frame the torch moves the worm along its burn and strikes what rests ahead", "[blow torch]") {
    Torch field;
    field.solid(0, 101, 64, 128);
    const EntityBlock& enemy = field.place_worm(2, 1, 32, 100);
    field.enter();
    field.tick();
    const WormBlock& block = field.torcher().block;
    CHECK(block.walk_phase == 3932u);
    CHECK(block.walk_cycle == 0);
    CHECK(block.tool_ms == 4980);
    // 9 pixels a turn of the burn, from where it started.
    CHECK(field.body().x == Fixed::from_raw(px(20).raw() + 9 * 3932));
    CHECK(field.body().y == px(100));
    // The enemy 12 pixels ahead was struck: pushed and hurt.
    CHECK(enemy.speed_x.raw() > 0);
    CHECK(state_of(field.torcher()) == WormState::BLOW_TORCH);
}

TEST_CASE("each turn of the burn starts again from where the worm is", "[blow torch]") {
    Torch field;
    field.solid(0, 101, 64, 128);
    field.enter();
    field.torcher().block.walk_phase = 0x10000 - 3932;
    field.body().x = px(25);
    field.tick();
    const WormBlock& block = field.torcher().block;
    CHECK(block.walk_cycle == 1);
    CHECK(block.walk_start_x == px(25).raw());
    CHECK(field.body().x == px(25));
}

TEST_CASE("the torch cuts its tunnel by its aim and the way the worm faces", "[blow torch]") {
    struct Case {
        std::int32_t facing;
        std::int32_t aim;
        std::int32_t type;
    };

    for (const Case& test : {Case{1, LEVEL_AIM, 10}, Case{1, 0x10000, 9}, Case{1, 0, 11}, Case{-1, LEVEL_AIM, 7},
                             Case{-1, 0x10000, 6}, Case{-1, 0, 8}}) {
        INFO("facing " << test.facing << " aim " << test.aim);
        Torch field;
        field.solid(0, 0, 64, 128);
        field.enter();
        field.torcher().block.facing = test.facing;
        field.torcher().block.aim_angle = test.aim;
        field.tick();
        // Facing left the worm moves left of pixel 20 at once.
        CHECK(field.cut_type(test.facing > 0 ? 20 : 19, 100) == test.type);
    }
}

TEST_CASE("the torch stops where the worm cannot follow, has burned out of the ground or runs out", "[blow torch]") {
    // Stuck in solid ground that no cut clears.
    Torch stuck;
    stuck.solid(0, 0, 64, 128);
    stuck.state.setup.landscape_cuts = {};
    stuck.enter();
    stuck.tick();
    CHECK(state_of(stuck.torcher()) == WormState::IDLE);

    // Nothing below: it goes back to where it was.
    Torch out;
    out.enter();
    out.tick();
    CHECK(state_of(out.torcher()) == WormState::IDLE);
    CHECK(out.body().x == px(20));
    CHECK(out.body().y == px(100));

    // The burn's time is up.
    Torch spent;
    spent.solid(0, 101, 64, 128);
    spent.enter();
    spent.torcher().block.tool_ms = 20;
    spent.tick();
    CHECK(state_of(spent.torcher()) == WormState::IDLE);
    // Spent, it is not looked at.
    const auto& boxes = spent.state.transient.camera_focus.by_reason;
    CHECK(std::ranges::none_of(boxes, [](const FocusBox& box) { return box.used != 0; }));
}

TEST_CASE("the torch sinks the worm into the room below it, two pixels short of the ground", "[blow torch]") {
    struct Case {
        std::int32_t ground;
        std::int32_t y;
    };

    for (const Case& test : {Case{106, 103}, Case{105, 102}, Case{104, 101}, Case{103, 100}, Case{101, 100}}) {
        INFO("ground from row " << test.ground);
        Torch field;
        field.solid(0, test.ground, 64, 128);
        field.enter();
        field.tick();
        CHECK(field.body().y == px(test.y));
        CHECK(state_of(field.torcher()) == WormState::BLOW_TORCH);
        // Burning on, it is looked at.
        const auto& boxes = field.state.transient.camera_focus.by_reason;
        CHECK(std::ranges::any_of(boxes, [](const FocusBox& box) { return box.used != 0; }));
    }
}

TEST_CASE("the torch waits while another animation plays", "[blow torch]") {
    Torch field;
    field.solid(0, 101, 64, 128);
    field.enter();
    reset_animation(field.torcher().animation);
    queue_animation(field.torcher().animation, 141, field.state);
    field.tick();
    CHECK(field.torcher().block.walk_phase == 0u);
    CHECK(field.body().x == px(20));
}

TEST_CASE("leaving the torch, a worm with ground within six pixels drops onto it and shows its weapon",
          "[blow torch]") {
    for (const std::int32_t ground : {104, 107, 101}) {
        INFO("ground from row " << ground);
        Torch field;
        field.solid(0, ground, 64, 128);
        field.enter();
        field.body().resting = 1;
        field.torcher().block.probe_ground = 0;
        field.as_worm([](Worm& worm, MatchDelivery& delivery) { leave_blow_torch(worm, delivery); });
        CHECK(field.body().settle_hold == 0);

        if (ground == 107) {
            // Too far down: it stays.
            CHECK(field.body().y == px(100));
            CHECK(field.torcher().block.probe_ground == 0u);
            continue;
        }

        CHECK(field.body().y == px(ground - 1));
        CHECK(field.body().resting == (ground == 101 ? 1 : 0));
        CHECK(field.torcher().block.probe_ground == 1u);
        CHECK(field.torcher().animation.glyph == 143);
        CHECK(field.torcher().animation.value == LEVEL_AIM);
    }
}

TEST_CASE("from control rules 2 the torch reaches swinging worms, from 8 jumping ones", "[blow torch]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{2, Layer::SWINGING_WORMS, true}, Case{1, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        INFO("rules " << int{test.rules} << " layer " << std::to_underlying(test.layer));
        Torch field;
        field.state.setup.control_rules = test.rules;
        field.solid(0, 101, 64, 128);
        EntityBlock& enemy = field.place_worm(2, 1, 32, 100);
        enemy.layer = test.layer;
        field.enter();
        field.tick();
        CHECK((enemy.speed_x.raw() > 0) == test.struck);
    }
}

TEST_CASE("a weapon past the table burns with the empty definition", "[blow torch]") {
    Torch field;
    field.solid(0, 101, 64, 128);
    field.torcher().block.weapon = 999;
    field.enter();
    CHECK(field.torcher().block.tool_ms == 0);
    field.tick();
    CHECK(field.torcher().block.walk_phase == 3932u);
}