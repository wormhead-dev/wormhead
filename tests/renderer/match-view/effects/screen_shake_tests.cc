// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view::ScreenShake: what explosions in a rain of
// projectiles, an earthquake and the sky's flash leave in the frame's shake,
// its settling, and the offset it puts on the drain's camera.
#include <wh/renderer/match_view/effects/screen_shake.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <memory>
#include <variant>

using wh::math::Fixed;
using wh::renderer::match_view::ScreenShake;

namespace {

namespace sim = wh::sim;

struct Fixture {
    std::unique_ptr<sim::MatchState> match = std::make_unique<sim::MatchState>();
    sim::ObjectId manager_id{};

    Fixture() { manager_id = match->objects.add_root(sim::Manager{}); }

    sim::ManagerFrameBlock& frame() { return std::get<sim::Manager>(match->objects.at(manager_id).kind).frame; }
};

sim::ExplosionEffects blast(sim::MessageId cause = sim::MessageId::EXPLOSION) {
    sim::ExplosionEffects effects{};
    effects.cause = cause;
    return effects;
}

}  // namespace

TEST_CASE("explosions in a rain of projectiles push the shake up to 32, and it settles", "[screen-shake]") {
    Fixture fixture;
    ScreenShake shake;
    // No rain: nothing; other events are not explosions.
    shake.on_event(blast());
    shake.on_event(sim::PanelKeptOut{});
    shake.after_step(*fixture.match);
    CHECK(shake.amount() == 0);
    fixture.frame().rain_left = 3;

    for (int count = 0; count < 5; ++count) {
        shake.on_event(blast());
    }

    shake.on_event(blast(sim::MessageId{118}));  // the landscape's own, not the manager's
    shake.after_step(*fixture.match);
    // At most 0x200000, then a tenth of the way back.
    CHECK(shake.amount() == 0x200000 - 209696);
    // A rain that has stopped still counts for the step it stopped in.
    fixture.frame().rain_left = 0;
    shake.on_event(blast());
    shake.after_step(*fixture.match);
    CHECK(shake.amount() > 0x200000 - 209696 - 0x80000);

    // Within 1966 of 0 it is 0.
    for (int step = 0; step < 200; ++step) {
        shake.after_step(*fixture.match);
    }

    CHECK(shake.amount() == 0);
    // A match without its manager yet changes nothing.
    shake.after_step(*std::make_unique<sim::MatchState>());
    CHECK(shake.amount() == 0);
}

TEST_CASE("an earthquake or a flash sets the shake to 8 times its strength, and to 0 as it ends", "[screen-shake]") {
    Fixture fixture;
    ScreenShake shake;
    sim::ManagerFrameBlock& frame = fixture.frame();
    frame.quake_target = Fixed::from_raw(0x4000);
    frame.quake = Fixed::from_raw(0xCCC);
    shake.after_step(*fixture.match);
    CHECK(shake.amount() == 8 * 0xCCC);
    // Down to 0 exactly: 0.
    frame.quake_target = Fixed{};
    frame.quake = Fixed{};
    shake.after_step(*fixture.match);
    CHECK(shake.amount() == 0);
    // The flash the same way, after the earthquake.
    frame.flash_target = 0x4000;
    frame.flash = 0xCCC;
    shake.after_step(*fixture.match);
    CHECK(shake.amount() == 8 * 0xCCC);
    // Past 0 by the clamp, not exactly: the settled amount stays.
    frame.flash_target = 0;
    frame.flash = 0;
    shake.after_step(*fixture.match);
    CHECK(shake.amount() == 0);
    frame.flash = 0x100;
    shake.after_step(*fixture.match);
    const std::int32_t held = shake.amount();
    frame.flash = 0;
    shake.after_step(*fixture.match);
    CHECK(shake.amount() < held);
    CHECK(shake.amount() > 0);
}

TEST_CASE("the drain's camera moves across by the shake times a cosine of the frames", "[screen-shake]") {
    Fixture fixture;
    ScreenShake shake;
    fixture.frame().quake_target = Fixed::from_raw(0x4000);
    fixture.frame().quake = Fixed::from_raw(0x2000);
    shake.after_step(*fixture.match);
    REQUIRE(shake.amount() == 0x10000);
    CHECK(shake.offset(0, 0) == Fixed::from_int(1));
    // 7 * (51493 + (1 << 16)) / 50 is a quarter turn, 7 * (37450 + (3 << 16))
    // / 50 a half.
    CHECK(shake.offset(51493, 1) == Fixed{});
    CHECK(shake.offset(37450, 3) == Fixed::from_int(-1));
}
