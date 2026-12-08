// SPDX-License-Identifier: GPL-3.0-or-later
// The Dragon Ball (weapons/dragon_ball.cc): the throw, the frame and its
// reach.
#include <weapons/dragon_ball.hh>

#include <wh/math/angle.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::put_word;
using wh::sim::testing::px;

namespace {

// A Dragon Ball pushing at 90 degrees with strength 50 and damage 30, its
// range 100 ms.
WeaponDef ball_weapon(std::int32_t range_ms = 100) {
    WeaponDef weapon{};
    weapon.aim_style = AimStyle::IN_PLACE;
    weapon.type = std::to_underlying(InPlaceType::DRAGON_BALL);
    weapon.options = 7;
    weapon.parameter = 3;
    put_word(weapon, 0x40, 11);
    put_word(weapon, 0x44, 30);
    put_word(weapon, 0x48, 90);
    put_word(weapon, 0x4C, 50);
    put_word(weapon, 0x50, range_ms);
    return weapon;
}

// Teams 1 and 2 with a worm each on the 64 pixel square test map, its sides
// at 0 and 64, with the projectiles' launcher.
struct Court : TestWorld {
    explicit Court(bool with_launcher = true) : TestWorld({1, 1}) {
        state.setup.map_left = px(0);
        state.setup.map_right = px(64);

        if (with_launcher) {
            EventListener listener{};
            listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::LAUNCHER)};
            state.objects.add(root, listener);
        }
    }

    // Team `team`'s worm throws from (x, y) at `speed` pixels a frame.
    ObjectId toss(std::int32_t x, std::int32_t y, std::int32_t speed, std::int32_t team = 1,
                  const WeaponDef& weapon = ball_weapon()) {
        LaunchParams launch{};
        launch.team = team;
        launch.worm = 1;
        launch.x = px(x);
        launch.y = px(y);
        launch.speed_x = Fixed::from_raw(speed);
        const std::size_t before = state.objects.size();
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { throw_dragon_ball(delivery, weapon, launch); });
        return state.objects.size() == before ? NO_OBJECT : std::prev(state.objects.end())->id;
    }

    DragonBallBlock& ball(ObjectId id) { return state.objects.get<DragonBall>(id).block; }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }
};

}  // namespace

TEST_CASE("a Dragon Ball starts where the worm throws it with the weapon's words", "[dragon ball]") {
    Court court;
    const ObjectId id = court.toss(10, 20, 0x10000);
    REQUIRE(id != NO_OBJECT);
    const DragonBallBlock& ball = court.ball(id);
    CHECK(ball.x == px(10));
    CHECK(ball.y == px(20));
    CHECK(ball.options == 7);
    CHECK(ball.hit_sound == 3);
    CHECK(ball.sprite == 11);
    CHECK(ball.damage == 30);
    CHECK(ball.degrees == 90);
    CHECK(ball.strength == 50);
    CHECK(ball.range_ms == 100);
    CHECK(ball.launch.team == 1);
    CHECK(court.state.data.frame.physics_countdown == 12);
    Court bare(false);
    CHECK(bare.toss(10, 20, 0x10000) == NO_OBJECT);
    CHECK(bare.noted("a Dragon Ball without its launcher"));
}

TEST_CASE("a Dragon Ball flies six times its speed a frame and bursts at the end of its range", "[dragon ball]") {
    Court court;
    const ObjectId id = court.toss(10, 20, 0x2000);

    for (int frame = 0; frame < 4; ++frame) {
        court.frame(id);
        REQUIRE_FALSE(court.gone(id));
    }

    CHECK(court.ball(id).x == px(10) + Fixed::from_raw(4 * 6 * 0x2000));
    CHECK(court.ball(id).spin == 4 * 6553);
    CHECK(court.ball(id).range_ms == 20);
    court.frame(id);
    CHECK(court.gone(id));
    // It bursts into a Fire Punch's puff where it is.
    CHECK(court.events.told<StrikePuffed>() ==
          std::vector{StrikePuffed{.x = px(10) + Fixed::from_raw(5 * 6 * 0x2000), .y = px(20), .sprite = 79}});
    // A ball with no range left bursts at its first frame.
    Court endless;
    const ObjectId lasting = endless.toss(10, 20, 0, 1, ball_weapon(0));
    endless.frame(lasting);
    CHECK(endless.gone(lasting));
}

TEST_CASE("a Dragon Ball bursts on the landscape, and is gone 32 px past the map's sides", "[dragon ball]") {
    Court court;
    court.solid(10, 20, 11, 21);
    const ObjectId id = court.toss(10, 20, 0);
    court.frame(id);
    CHECK(court.gone(id));

    for (const std::int32_t x : {-32, -33, 96, 97}) {
        CAPTURE(x);
        Court wide;
        const ObjectId ball = wide.toss(x, 20, 0, 1, ball_weapon(1000));
        wide.frame(ball);
        CHECK(wide.gone(ball) == (x == -33 || x == 97));
        // Gone past the sides, it does not burst.
        CHECK(wide.events.told<StrikePuffed>().empty());
    }
}

TEST_CASE("a Dragon Ball pushes the first worm within 4 px across and 20 down, its way", "[dragon ball]") {
    for (const std::int32_t speed : {0x10000, -0x10000}) {
        CAPTURE(speed);
        Court court;
        Worm& target = court.worm(2, 1);
        target.entity.block.x = px(20);
        target.entity.block.y = px(30);
        const ObjectId id = court.toss(20 - 6 * (speed >> 16), 15, speed, 1, ball_weapon(1000));
        court.frame(id);
        CHECK(court.gone(id));
        const std::int32_t sine = wh::math::sine(wh::math::Angle{0x4000}).raw();
        const std::int32_t cosine = wh::math::cosine(wh::math::Angle{0x4000}).raw();
        CHECK(target.entity.block.speed_x.raw() == 50 * sine / (speed < 0 ? -10 : 10));
        CHECK(target.entity.block.speed_y.raw() == 50 * cosine / -10);
    }

    // Out of reach it flies on.
    for (const auto& [x, y] : {std::pair{24, 30}, std::pair{20, 35}}) {
        CAPTURE(x, y);
        Court court;
        court.worm(2, 1).entity.block.x = px(x);
        court.worm(2, 1).entity.block.y = px(y);
        const ObjectId id = court.toss(20, 15, 0, 1, ball_weapon(1000));
        court.frame(id);
        CHECK_FALSE(court.gone(id));
    }
}

TEST_CASE("a Dragon Ball passes through what its team's phasing passes through", "[dragon ball]") {
    struct Case {
        std::uint8_t enemy_phasing;
        std::int32_t team;
        bool pushed;
    };

    for (const Case& test : {Case{2, 1, false}, Case{1, 1, true}, Case{2, 0, true}}) {
        CAPTURE(test.enemy_phasing, test.team);
        Court court;
        court.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy_phasing);
        court.worm(2, 1).entity.block.x = px(20);
        court.worm(2, 1).entity.block.y = px(20);
        const ObjectId id = court.toss(20, 20, 0, test.team, ball_weapon(1000));
        court.frame(id);
        CHECK(court.gone(id) == test.pushed);
    }

    // The thrower's own team is its ally: the friendly phasing decides.
    for (const std::uint8_t friendly_phasing : {std::uint8_t{2}, std::uint8_t{1}}) {
        CAPTURE(friendly_phasing);
        Court court;
        court.state.settings.friendly_phasing = static_cast<Phasing>(friendly_phasing);
        court.state.settings.enemy_phasing = Phasing::NONE;
        court.worm(1, 1).entity.block.x = px(20);
        court.worm(1, 1).entity.block.y = px(20);
        court.worm(2, 1).entity.block.x = px(60);
        const ObjectId id = court.toss(20, 20, 0, 1, ball_weapon(1000));
        court.frame(id);
        CHECK(court.gone(id) == (static_cast<Phasing>(friendly_phasing) < Phasing::ENTITIES));
    }

    // An entity of no team is pushed whatever the phasing.
    Court stones;
    stones.state.settings.enemy_phasing = Phasing::DAMAGE;
    stones.add_stone(40, 20, layer_bit(Layer::LANDSCAPE), Layer::MINES);
    const ObjectId id = stones.toss(40, 20, 0, 1, ball_weapon(1000));
    stones.frame(id);
    CHECK(stones.gone(id));
}

TEST_CASE("from control rules 2 a Dragon Ball reaches swinging worms, from 8 jumping ones", "[dragon ball]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool reached;
    };

    for (const Case& test : {Case{2, Layer::SWINGING_WORMS, true}, Case{1, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        CAPTURE(test.rules, test.layer);
        Court court;
        court.state.setup.control_rules = test.rules;
        court.add_stone(40, 20, layer_bit(Layer::LANDSCAPE), test.layer);
        const ObjectId id = court.toss(40, 20, 0, 0, ball_weapon(1000));
        court.frame(id);
        CHECK(court.gone(id) == test.reached);
    }

    // A slot emptied in the world's list is passed by.
    Court emptied;
    destroy_entity(emptied.state, emptied.add_stone(40, 20));
    const ObjectId id = emptied.toss(40, 20, 0, 0, ball_weapon(1000));
    emptied.frame(id);
    CHECK_FALSE(emptied.gone(id));
}

TEST_CASE("a Dragon Ball takes no message but its frame", "[dragon ball]") {
    Court court;
    const ObjectId id = court.toss(10, 20, 0x10000);
    court.deliver(id, Message{.id = MessageId::RENDER});
    CHECK(court.ball(id).x == px(10));
}

TEST_CASE("a Dragon Ball's hit queues the weapon's sound where the ball is", "[dragon ball]") {
    Court court;
    Worm& target = court.worm(2, 1);
    target.entity.block.x = px(20);
    target.entity.block.y = px(30);
    const ObjectId id = court.toss(14, 15, 0x10000, 1, ball_weapon(1000));
    court.frame(id);
    const auto queued = court.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample{3}});
    CHECK(queued[0].priority == 5);
    CHECK(queued[0].source.from == Heard::POINT);
    // Out of reach it flies on, silent.
    Court miss;
    miss.worm(2, 1).entity.block.x = px(40);
    const ObjectId other = miss.toss(20, 15, 0, 1, ball_weapon(1000));
    miss.frame(other);
    CHECK(miss.events.told<SoundQueued>().empty());
}
