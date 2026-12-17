// SPDX-License-Identifier: GPL-3.0-or-later
// wh::renderer::match_view's worm sprites: the body's sprite and its records,
// the jet pack's flames, the lock cloud and the turn arrow.
#include <wh/renderer/match_view/worms/worm_draw.hh>

#include <catch2/catch_test_macros.hpp>

#include <array>
#include <cstdint>
#include <limits>
#include <vector>

using wh::math::Fixed;
using wh::renderer::Record;
using wh::renderer::SortKey;
using wh::renderer::WorldSprite;
using wh::renderer::match_view::BodySprite;
using wh::renderer::match_view::WormDrawError;
using wh::renderer::match_view::WormScene;
namespace renderer = wh::renderer;

namespace {

constexpr std::uint32_t FLIP = 0x40000;
constexpr std::uint32_t PLAIN_GLYPH = 0x300;  // in no glyph set

WormScene standing() {
    WormScene worm;
    worm.state = wh::sim::WormState::IDLE;
    worm.x = Fixed::from_int(100);
    worm.y = Fixed::from_int(200);
    worm.handle = 3;
    worm.facing = -1;
    worm.animation_glyph = static_cast<std::int32_t>(PLAIN_GLYPH);
    worm.animation_value = 0x1234;
    worm.logic_version = 500;
    return worm;
}

BodySprite sprite_of(const WormScene& worm) {
    const auto sprite = wh::renderer::match_view::body_sprite(worm);
    REQUIRE(sprite.has_value());
    return *sprite;
}

std::vector<Record> drawn(const WormScene& worm, void (*draw)(const WormScene&, renderer::DrawList&)) {
    renderer::DrawList list;
    draw(worm, list);
    return {list.records().begin(), list.records().end()};
}

}  // namespace

TEST_CASE("a worm sorts by its own handle while it holds a slot, else by the registry's", "[worm-draw]") {
    std::array<std::uint32_t, wh::renderer::match_view::HANDLE_SLOTS> handles{};
    handles[7] = 99;
    CHECK(wh::renderer::match_view::draw_handle(7, handles, 0x400, 5) == 99);
    CHECK(wh::renderer::match_view::draw_handle(-1, handles, 0x400, 5) == 0x400);
    CHECK(wh::renderer::match_view::draw_handle(-1, handles, 0x100, 5) == 5);
    CHECK(wh::renderer::match_view::draw_handle(-1, handles, 0x80000000, 5) == 5);  // compared signed
}

TEST_CASE("the body is its animation's glyph and value, flipped when it faces right", "[worm-draw]") {
    WormScene worm = standing();
    CHECK(sprite_of(worm) == BodySprite{PLAIN_GLYPH, Fixed::from_int(100), Fixed::from_int(200), 0x1234});
    worm.facing = 1;
    CHECK(sprite_of(worm).glyph == (PLAIN_GLYPH ^ FLIP));
}

TEST_CASE("on the jet pack the body flips by its lean and nothing else changes", "[worm-draw]") {
    WormScene worm = standing();
    worm.state = wh::sim::WormState::JET_PACK;
    worm.facing = 1;
    worm.animation_glyph = 0x89;
    worm.jet_pack_lean = 0;
    CHECK(sprite_of(worm) == BodySprite{0x89 ^ FLIP, Fixed::from_int(100), Fixed::from_int(200), 0x1234});
    worm.jet_pack_lean = -1;
    CHECK(sprite_of(worm).glyph == 0x89);
}

TEST_CASE("walking, the body slides across the step from where it began", "[worm-draw]") {
    WormScene worm = standing();
    worm.state = wh::sim::WormState::WALKING;
    worm.animation_glyph = 0x89;
    worm.slope_direction = wh::sim::SlopeStance::LEVEL;
    worm.walk_start_x = Fixed::from_int(90);
    worm.walk_phase = 0;
    worm.walk_direction = -1;
    worm.facing = -1;  // facing the way it walks: at the step's start
    CHECK(sprite_of(worm) == BodySprite{0x89, Fixed::from_int(90), Fixed::from_int(200), 0x1234});
    // Against it: the phase mirrored (0xAAAA), the ease at 0 and at 9/15
    // (0.5 + 8.5 = 9 px) the other way.
    worm.facing = 1;
    CHECK(sprite_of(worm) == BodySprite{0x89 ^ FLIP, Fixed::from_int(81), Fixed::from_int(200), 0xAAAA});
    worm.animation_glyph = static_cast<std::int32_t>(PLAIN_GLYPH);
    CHECK(sprite_of(worm).x == Fixed::from_int(100));

    worm.state = wh::sim::WormState::BLOW_TORCH;
    worm.animation_glyph = 0x8C;
    worm.aim_angle = 0x8000;
    CHECK(sprite_of(worm).x == Fixed::from_int(90));
    worm.animation_glyph = static_cast<std::int32_t>(PLAIN_GLYPH);
    CHECK(sprite_of(worm).x == Fixed::from_int(100));
}

TEST_CASE("the aim's glyph follows the aim angle, in eight steps from logic version 0x38", "[worm-draw]") {
    WormScene worm = standing();
    worm.animation_glyph = 0x8C;
    const auto glyph_at = [&](std::int32_t aim) {
        worm.aim_angle = aim;
        return sprite_of(worm).glyph;
    };
    CHECK(glyph_at(0x8000) == 0x8C);
    CHECK(glyph_at(0x6000) == 0x8E);
    CHECK(glyph_at(0xA000) == 0x8D);
    CHECK(glyph_at(0) == 0x8E);
    CHECK(glyph_at(0xE000) == 0x8D);
    worm.logic_version = 0x37;
    CHECK(glyph_at(0x8000) == 0x8C);
    CHECK(glyph_at(0) == 0x8E);
    CHECK(glyph_at(0x5556) == 0x8E);
    CHECK(glyph_at(0xAAAA) == 0x8D);
    CHECK(glyph_at(0xC000) == 0x8D);
}

TEST_CASE("the walking and standing glyphs lean with the slope", "[worm-draw]") {
    WormScene worm = standing();
    worm.animation_glyph = 0x18A;
    worm.slope_direction = wh::sim::SlopeStance::UPHILL;
    CHECK(sprite_of(worm).glyph == 0x18B);
    worm.slope_direction = wh::sim::SlopeStance::DOWNHILL;
    CHECK(sprite_of(worm).glyph == 0x18C);
    worm.slope_direction = wh::sim::SlopeStance::LEVEL;
    CHECK(sprite_of(worm).glyph == 0x18A);
    worm.slope_direction = wh::sim::SlopeStance::DOWNHILL;
    worm.animation_glyph = 0x160;
    CHECK(sprite_of(worm).glyph == 0x162);
    worm.animation_glyph = 0x800160;
    CHECK(sprite_of(worm).glyph == 0x800162);
    worm.logic_version = 0x5C;
    CHECK(sprite_of(worm).glyph == 0x800160);
    worm.animation_glyph = 0x160;
    CHECK(sprite_of(worm).glyph == 0x160);
    worm.animation_glyph = static_cast<std::int32_t>(PLAIN_GLYPH);
    CHECK(sprite_of(worm).glyph == PLAIN_GLYPH);
}

TEST_CASE("the teleport shimmers and the bow draws by their values", "[worm-draw]") {
    WormScene worm = standing();
    worm.animation_glyph = 0x1A8;
    worm.teleport_progress = 0x3000;
    CHECK(sprite_of(worm).phase == 0x6000);
    worm.teleport_progress = 0xC000;
    CHECK(sprite_of(worm).phase == 0x8000);

    worm.animation_glyph = 0x228;
    const auto phase_at = [&](std::int32_t value) {
        worm.animation_value = value;
        return sprite_of(worm).phase;
    };
    CHECK(phase_at(0) == 0);
    CHECK(phase_at(0xFFFF) == 0x10000);
    CHECK(phase_at(0x6000) == 0x4000);
    worm.animation_glyph = 0x204;
    CHECK(phase_at(0) == 0);
    worm.animation_glyph = 0x22B;
    CHECK(phase_at(0) == 0);
}

TEST_CASE("flying, the three frames follow where the worm is", "[worm-draw]") {
    WormScene worm = standing();
    worm.animation_glyph = 0x95;
    const auto glyph_at = [&](std::int32_t x) {
        worm.x = Fixed::from_int(x);
        worm.y = Fixed();
        return sprite_of(worm).glyph;
    };
    CHECK(glyph_at(0) == 0x95);
    CHECK(glyph_at(20) == 0x96);
    CHECK(glyph_at(40) == 0x97);
    CHECK(glyph_at(60) == 0x96);
}

TEST_CASE("rolling, the body spins with its speed over the roll factor's circumference", "[worm-draw]") {
    WormScene worm = standing();
    worm.state = wh::sim::WormState::KNOCKED;
    worm.facing = 1;
    worm.roll_factor = 0x10000;
    worm.speed_x = Fixed::from_raw(0x6487E);  // one turn a step
    worm.angle = 0x1000;
    worm.step_fraction = 0x8000;
    CHECK(sprite_of(worm).phase == 0x9000);

    worm.state = wh::sim::WormState::FLYING;
    worm.facing = -1;
    worm.speed_x = Fixed::from_raw(-1);
    worm.speed_y = Fixed::from_raw(3 * 0x6487E);  // a third of it is the larger: turned back
    worm.angle = 0;
    worm.step_fraction = 0x4000;
    CHECK(sprite_of(worm).phase == -0xC000);
    worm.speed_x = Fixed::from_raw(1);
    CHECK(sprite_of(worm).phase == -0x4000);

    worm.roll_factor = 0;
    CHECK(wh::renderer::match_view::body_sprite(worm).error() == WormDrawError::ROLL_WITHOUT_FACTOR);
    worm.roll_factor = 1;
    worm.speed_y = Fixed();
    worm.speed_x = Fixed::from_raw(std::numeric_limits<std::int32_t>::max());
    CHECK(wh::renderer::match_view::body_sprite(worm).error() == WormDrawError::ROLL_DIVIDE_FAULT);
}

TEST_CASE("spinning and tumbling, the body turns with the worm's angle", "[worm-draw]") {
    WormScene worm = standing();
    worm.state = wh::sim::WormState::NINJA_ROPE;
    worm.facing = 1;
    worm.angle = 0x1000;
    CHECK(sprite_of(worm).phase == 0x3200);
    worm.state = wh::sim::WormState::BUNGEE;
    worm.facing = -1;
    CHECK(sprite_of(worm).phase == 0x17600);
    worm.logic_version = 7;
    worm.facing = 1;
    worm.angle = 0xF000;  // 0x7000 from upright
    CHECK(sprite_of(worm).phase == 0x4000);
    worm.angle = 0x8000;
    CHECK(sprite_of(worm).phase == 0);
    worm.angle = 0x7000;  // 0xF000 from upright: held at 0xA000
    CHECK(sprite_of(worm).phase == 0);
}

TEST_CASE("the body is pushed in front of the land in some states, tinted invisible or sick", "[worm-draw]") {
    WormScene worm = standing();
    const auto body = [&] {
        renderer::DrawList list;
        REQUIRE(wh::renderer::match_view::draw_body(worm, list).has_value());
        return std::get<WorldSprite>(list.records().front());
    };
    CHECK(body() == WorldSprite{SortKey{0xD000C}, Fixed::from_int(100), Fixed::from_int(200), PLAIN_GLYPH, 0x1234});

    using enum wh::sim::WormState;
    for (const wh::sim::WormState state : {CHARGING, AXE, SETTLING, SUICIDE_BOMBER, FIRING_AGAIN}) {
        worm.state = state;
        CHECK(body().key == SortKey{0xC000C});
    }

    for (const wh::sim::WormState state : {AIMING, LANDING_HARD, TUMBLING_NEW, IDLE_BLOCKED}) {
        worm.state = state;
        CHECK(body().key == SortKey{0xD000C});
    }

    worm.invisible = true;
    CHECK(body().sprite == (PLAIN_GLYPH | 0x200000));
    worm.poisoned = true;
    CHECK(body().sprite == (PLAIN_GLYPH | 0x600000));

    worm.state = wh::sim::WormState::KNOCKED;
    worm.roll_factor = 0;
    renderer::DrawList list;
    CHECK(wh::renderer::match_view::draw_body(worm, list).error() == WormDrawError::ROLL_WITHOUT_FACTOR);
    CHECK(list.records().empty());
}

TEST_CASE("the jet pack's flames lean away from where the worm leans", "[worm-draw]") {
    WormScene worm = standing();
    CHECK(drawn(worm, wh::renderer::match_view::draw_jet_pack_flames).empty());
    worm.state = wh::sim::WormState::JET_PACK;
    worm.jet_pack_lean = 0x38000;  // 3.5: the big flame 14 px back, the small one 7
    worm.thrust_x = 5;
    worm.thrust_y = 6;
    CHECK(drawn(worm, wh::renderer::match_view::draw_jet_pack_flames) ==
          std::vector<Record>{WorldSprite{SortKey{0xD000D}, Fixed::from_int(86), Fixed::from_int(203), 0xAB | FLIP, 5},
                              WorldSprite{SortKey{0xD000D}, Fixed::from_int(93), Fixed::from_int(216), 0xAC, 6}});
    worm.jet_pack_lean = 0;
    CHECK(std::get<WorldSprite>(drawn(worm, wh::renderer::match_view::draw_jet_pack_flames).front()).sprite == 0xAB);
}

TEST_CASE("a locked position shows its cloud over the worm, then over the position", "[worm-draw]") {
    WormScene worm = standing();
    CHECK(drawn(worm, wh::renderer::match_view::draw_lock_cloud).empty());
    worm.lock_state = wh::sim::PositionLock::ARMED;
    worm.lock_progress = 77;
    worm.lock_x = Fixed::from_int(10);
    worm.lock_y = Fixed::from_int(20);
    CHECK(
        drawn(worm, wh::renderer::match_view::draw_lock_cloud) ==
        std::vector<Record>{WorldSprite{SortKey{0xD000B}, Fixed::from_raw(0x6C0000), Fixed::from_int(168), 0x88, 77}});
    worm.lock_state = wh::sim::PositionLock::HOLDING;
    CHECK(
        drawn(worm, wh::renderer::match_view::draw_lock_cloud) ==
        std::vector<Record>{WorldSprite{SortKey{0xD000B}, Fixed::from_raw(0x120000), Fixed::from_int(-12), 0x88, 77}});
}

TEST_CASE("the turn arrow eases toward its height between steps, in its team's colour", "[worm-draw]") {
    WormScene worm = standing();
    CHECK(drawn(worm, wh::renderer::match_view::draw_turn_arrow).empty());
    worm.team_colour = 2;
    worm.frame_count = 25;
    worm.between_steps = 0x10000;
    const auto arrow = [&](std::int32_t factor, std::int32_t target) {
        worm.arrow_factor = factor;
        worm.arrow_target = target;
        return std::get<WorldSprite>(drawn(worm, wh::renderer::match_view::draw_turn_arrow).front());
    };
    // The arrow hangs at (y + 384) * height - 464: at height 1, 80 px above
    // the worm.
    const auto at_height = [](std::int32_t height) {
        constexpr std::int64_t HUNG = 0x2480000;  // (200 + 384) << 16
        // The pusher keeps whole pixels.
        return Fixed::from_int(Fixed::from_raw(static_cast<std::int32_t>((HUNG * height) >> 16) - 0x1D00000).whole());
    };
    CHECK(arrow(0x10000, 0x10000) ==
          WorldSprite{SortKey{0x30000}, Fixed::from_int(100), Fixed::from_int(120), 0x16, 0x8000});
    // A gap within 0x20C is closed at once, a larger one by a twentieth, at
    // least 0x20C.
    CHECK(arrow(0x10000, 0x10100).y == at_height(0x10100));
    CHECK(arrow(0x8000, 0x10000).y == at_height(0x8666));
    CHECK(arrow(0x10000, 0x10400).y == at_height(0x1020C));
    CHECK(arrow(0x10400, 0x10000).y == at_height(0x101F4));
    worm.shadowed_arrows = true;
    CHECK(arrow(0x10000, 0x10000).sprite == 0x1C);
}

TEST_CASE("the turn arrow is a readable mark, the worm body and lock cloud are not", "[worm-draw]") {
    WormScene worm = standing();
    worm.arrow_factor = 0x10000;
    worm.arrow_target = 0x10000;
    worm.between_steps = 0x10000;
    renderer::DrawList arrow;
    wh::renderer::match_view::draw_turn_arrow(worm, arrow);
    REQUIRE(arrow.readable().size() == 1);
    CHECK(arrow.readable()[0] == 1);

    worm.lock_state = wh::sim::PositionLock::ARMED;
    worm.lock_progress = 1;
    renderer::DrawList world;
    wh::renderer::match_view::draw_lock_cloud(worm, world);
    REQUIRE(wh::renderer::match_view::draw_body(worm, world).has_value());
    REQUIRE(world.readable().size() == 2);
    CHECK(world.readable()[0] == 0);
    CHECK(world.readable()[1] == 0);
}
