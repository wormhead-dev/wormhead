// SPDX-License-Identifier: GPL-3.0-or-later
// The Axe (worm_axe.cc): its launch and state AXE's frame.
#include <weapons/launch.hh>
#include <worms/animation.hh>
#include <worms/worm.hh>
#include <worms/worm_axe.hh>

#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <utility>

using namespace wh::sim;
using testing::TestWorld;

namespace {

constexpr auto AXE = static_cast<std::size_t>(Weapon::AXE);

// Worm 1 of team 1 at (20, 30) with the Axe in hand (options 0x150: the
// damage is its low byte, 0x50); worm 1 of team 2 rests 20 pixels ahead.
class Swing : public TestWorld {
public:
    explicit Swing(std::uint8_t rules = 0) : TestWorld({1, 1}) {
        for (auto& timing : state.setup.glyphs) {
            timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
        }

        state.setup.control_rules = rules;
        WeaponDef& weapon = state.setup.weapons[AXE];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::AXE);
        weapon.options = 0x150;
        place_worm(1, 1, 20, 30);
        place_worm(2, 1, 40, 30);
        worm(1, 1).block.weapon = AXE;
        worm(1, 1).block.facing = 1;
        record(2, 1).health = 100;
    }

    Worm& swinger() { return worm(1, 1); }

    template <typename F>
    void as_worm(const F& f) {
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { f(swinger(), delivery); });
    }

    void show(std::int32_t glyph, std::int32_t value) {
        swinger().entity.block.state = std::to_underlying(WormState::AXE);
        reset_animation(swinger().animation);
        queue_animation(swinger().animation, glyph, state);
        swinger().animation.value = value;
    }

    void tick() {
        as_worm([](Worm& worm, MatchDelivery& delivery) { tick_axe(worm, delivery); });
    }
};

}  // namespace

TEST_CASE("the Axe's shot puts the worm in state AXE, raising the axe", "[axe]") {
    Swing field;
    field.as_worm([&field](Worm&, MatchDelivery& delivery) {
        launch_shot(delivery, field.state.setup.weapons[AXE], LaunchParams{});
    });
    CHECK(state_of(field.swinger()) == WormState::AXE);
    CHECK(field.swinger().animation.glyph == 400);
    CHECK(field.state.unported.parts.empty());
}

TEST_CASE("the swing plays its three animations, then the worm stands", "[axe]") {
    struct Case {
        std::int32_t glyph;
        std::int32_t value;
        std::int32_t next_glyph;
        WormState state;
    };

    for (const Case& test : {Case{400, 0xFFFF, 400, WormState::AXE}, Case{400, 0x10000, 403, WormState::AXE},
                             Case{403, 0x10000, 406, WormState::AXE}, Case{406, 0xFFFF, 406, WormState::AXE},
                             Case{406, 0x10000, 406, WormState::IDLE}, Case{185, 0, 185, WormState::IDLE}}) {
        INFO("glyph " << test.glyph << " value " << test.value);
        Swing field;
        field.show(test.glyph, test.value);
        field.tick();
        CHECK(state_of(field.swinger()) == test.state);

        if (test.state == WormState::AXE) {
            CHECK(field.swinger().animation.glyph == test.next_glyph);
        }
    }
}

TEST_CASE("from a quarter of the swing down the axe strikes what rests ahead", "[axe]") {
    for (const std::int32_t value : {0x4000, 0x3FFF}) {
        INFO("value " << value);
        Swing field;
        field.show(403, value);
        field.tick();
        const bool struck = value >= 0x4000;
        CHECK((field.worm(2, 1).entity.block.speed_y.raw() > 0) == struck);
        CHECK(state_of(field.swinger()) == WormState::AXE);
    }
}

TEST_CASE("from control rules 3 the axe reaches swinging worms, from 8 jumping ones", "[axe]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{3, Layer::SWINGING_WORMS, true}, Case{2, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        INFO("rules " << int{test.rules} << " layer " << std::to_underlying(test.layer));
        Swing field(test.rules);
        field.worm(2, 1).entity.block.layer = test.layer;
        field.show(403, 0x4000);
        field.tick();
        CHECK((field.worm(2, 1).entity.block.speed_y.raw() > 0) == test.struck);
    }
}

TEST_CASE("a weapon past the table swings with the empty definition", "[axe]") {
    Swing field;
    field.swinger().block.weapon = 999;
    field.show(403, 0x4000);
    field.tick();
    // No damage, but the blow still lands.
    CHECK(field.worm(2, 1).entity.block.speed_y.raw() > 0);
    CHECK(field.record(2, 1).health == 100);
}

TEST_CASE("the axe's swing starts with its sound, and its blow is heard", "[axe]") {
    for (const std::int32_t value : {0x10000, 0xFFFF}) {
        INFO("value " << value);
        Swing field;
        field.show(400, value);
        field.tick();
        const auto started = field.events.told<SoundStarted>();
        REQUIRE(started.size() == (value == 0x10000 ? 1U : 0U));

        if (!started.empty()) {
            CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::VIKING_AXE_RELEASE});
            CHECK(started[0].priority == 3);
            CHECK(started[0].slot == SoundSlot{.owner = field.worm_id(1, 1), .field = 3});
        }
    }

    Swing field;
    field.show(403, 0x4000);
    field.tick();
    const auto queued = field.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::VIKING_AXE_IMPACT});
}
