// SPDX-License-Identifier: GPL-3.0-or-later
// The Kamikaze (worm_kamikaze.cc): state KAMIKAZE's entry and frame.
#include <manager/event_listener.hh>
#include <worms/worm.hh>
#include <worms/worm_kamikaze.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/sound.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string_view>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::put_word;
using wh::sim::testing::px;
using wh::sim::testing::solid_at;

namespace {

constexpr auto KAMIKAZE = static_cast<std::size_t>(Weapon::KAMIKAZE);
// The aim straight ahead, and half way down.
constexpr std::int32_t LEVEL_AIM = 0x8000;
constexpr std::int32_t DIAGONAL_AIM = 0x4000;

// Team 1's worm at pixel (100, 100) of an empty landscape 256 x 256, the
// water at 200, with the Kamikaze in hand: 100 ms of flight, a blast of 30,
// a strike of 25 damage pushing 40 tenths at 90 degrees; the straight and
// diagonal cut shapes are one pixel each. Team 2's worm stands far off.
class Sortie : public TestWorld {
public:
    Sortie() : TestWorld({1, 1}) {
        for (auto& timing : state.setup.glyphs) {
            timing = GlyphTiming{.speed = 0x10000, .wraps = 1, .divisor = 1};
        }

        state.settings.logic_version = 500;
        WeaponDef& weapon = state.setup.weapons[KAMIKAZE];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::KAMIKAZE);
        weapon.options = 100;
        put_word(weapon, 0x3C, 30);
        put_word(weapon, 0x44, 25);
        put_word(weapon, 0x48, 40);
        put_word(weapon, 0x4C, 90);

        for (const std::size_t type : {std::size_t{4}, std::size_t{5}}) {
            CollisionShape cut;
            cut.mask = testing::empty_mask(1, 1);
            testing::fill(cut.mask, 0, 0, 1, 1);
            state.setup.landscape_cuts[type] = cut;
        }

        state.landscape.mask = testing::empty_mask(256, 256);
        state.landscape.clip_right = 256;
        state.landscape.clip_bottom = 256;
        state.setup.map_width = 256;
        state.setup.map_height = 256;
        state.data.frame.water_level = 200;
        place_worm(1, 1, 100, 100);
        place_worm(2, 1, 250, 20);
        Worm& pilot = worm(1, 1);
        pilot.block.weapon = KAMIKAZE;
        pilot.block.facing = 1;
        pilot.block.aim_angle = LEVEL_AIM;
    }

    Worm& pilot() { return worm(1, 1); }

    EntityBlock& body() { return worm(1, 1).entity.block; }

    bool gone() { return state.objects.at(worm_id(1, 1)).removed; }

    void enter() {
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { set_state(pilot(), WormState::KAMIKAZE, delivery); });
    }

    KamikazeFlight tick() {
        KamikazeFlight flight = KamikazeFlight::GOES_ON;
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { flight = tick_kamikaze(pilot(), delivery); });
        return flight;
    }

    // Flying, the flight's time set, at pixel (x, y).
    void flying(std::int32_t x, std::int32_t y, std::int32_t flight_ms = 100) {
        body().state = std::to_underlying(WormState::KAMIKAZE);
        body().x = px(x);
        body().y = px(y);
        pilot().block.flight_ms = flight_ms;
    }
};

std::uint32_t secondary_after(std::uint32_t seed, int draws) {
    wh::math::Lcg random(seed);

    for (int draw = 0; draw < draws; ++draw) {
        random.next();
    }

    return random.state();
}

}  // namespace

TEST_CASE("the Kamikaze takes off along the aim from its whole pixel, its flight the weapon's time", "[kamikaze]") {
    Sortie flight;
    flight.body().x = Fixed::from_raw(0x648000);
    flight.state.settings.replay_kills = 19;
    flight.enter();
    REQUIRE(state_of(flight.pilot()) == WormState::KAMIKAZE);
    CHECK(flight.pilot().block.flight_ms == 100);
    // Glyph 225 less the aim's quarter turns, rounded.
    CHECK(flight.pilot().animation.glyph == 223);
    CHECK(flight.body().x == px(100));
    CHECK(flight.body().speed_x == Fixed::from_int(1));
    CHECK(flight.body().speed_y.raw() == 0);
    CHECK(flight.body().spin == 0);
    CHECK(flight.state.transient.replay_wanted == 1u);
    Sortie calm;
    calm.state.settings.replay_kills = 20;
    calm.enter();
    CHECK(calm.state.transient.replay_wanted == 0u);
}

TEST_CASE("the Kamikaze starts 24 pixels inside a map whose top blocks worms, or below a border", "[kamikaze]") {
    struct Case {
        bool roof;
        bool border;
        std::int32_t x;
        std::int32_t y;
        std::int32_t to_x;
        std::int32_t to_y;
    };

    for (const Case& test :
         {Case{true, false, 10, 10, 24, 24}, Case{true, false, 250, 250, 232, 232}, Case{false, true, 10, 10, 10, 24},
          Case{false, true, 10, 30, 10, 30}, Case{false, false, 10, 10, 10, 10}}) {
        CAPTURE(test.roof, test.border, test.x, test.y);
        Sortie flight;
        flight.state.settings.roof_without_border = test.roof;
        flight.state.setup.has_border = test.border;
        flight.body().x = px(test.x);
        flight.body().y = px(test.y);
        flight.enter();
        CHECK(flight.body().x == px(test.to_x));
        CHECK(flight.body().y == px(test.to_y));
    }
}

TEST_CASE("the Kamikaze flies 16 pixels a frame, cutting its tunnel while its flight lasts", "[kamikaze]") {
    Sortie flight;
    flight.flying(100, 100);
    flight.solid(100, 100, 101, 101);
    flight.state.data.random.secondary_random = 7;
    CHECK(flight.tick() == KamikazeFlight::GOES_ON);
    CHECK(flight.body().x == px(116));
    CHECK(flight.body().y == px(100));
    CHECK_FALSE(solid_at(flight.state, 100, 100));
    CHECK(flight.pilot().block.flight_ms == 80);
    // The flame's sparks draw four times from the second generator.
    CHECK(flight.state.data.random.secondary_random == secondary_after(7, 4));
    // With no flight left it cuts nothing before logic version 441, only
    // tests where it is (without the straight cut shape each notes itself).
    Sortie spent;
    spent.state.settings.logic_version = 440;
    spent.state.setup.landscape_cuts[4].reset();
    spent.flying(100, 100, 0);
    spent.tick();
    CHECK(spent.state.unported.parts ==
          std::vector<std::string_view>{
              "a landscape cut shape the game data did not give, tested against the landscape"});
}

TEST_CASE("a Kamikaze aimed on a diagonal flies three fifths as far each way, by the diagonal cut", "[kamikaze]") {
    Sortie flight;
    flight.pilot().block.aim_angle = DIAGONAL_AIM;
    flight.flying(100, 100);
    flight.state.setup.landscape_cuts[4].reset();
    flight.tick();
    CHECK(flight.body().x == Fixed::from_raw(px(100).raw() + 16 * 0x9999));
    CHECK(flight.body().y == Fixed::from_raw(px(100).raw() + 16 * 0x9999));
    CHECK(flight.state.unported.parts.empty());
    // Aiming straight down it goes down.
    Sortie back;
    back.pilot().block.facing = -1;
    back.pilot().block.aim_angle = 0;
    back.flying(100, 100);
    back.tick();
    CHECK(back.body().x == px(100));
    CHECK(back.body().y == px(116));
    // Facing left, level, it goes left.
    Sortie left;
    left.pilot().block.facing = -1;
    left.flying(100, 100);
    left.tick();
    CHECK(left.body().x == px(84));
    CHECK(left.body().y == px(100));
}

TEST_CASE("below logic version 60 the Kamikaze flies from its whole pixel", "[kamikaze]") {
    Sortie flight;
    flight.state.settings.logic_version = 59;
    flight.flying(100, 100);
    flight.body().x = Fixed::from_raw(px(100).raw() + 0x8000);
    flight.tick();
    CHECK(flight.body().x == px(116));
}

TEST_CASE("the Kamikaze strikes what it passes along the weapon's angle", "[kamikaze]") {
    Sortie flight;
    flight.place_worm(2, 1, 120, 100);
    flight.flying(100, 100);
    flight.tick();
    // 90 degrees at 40 tenths: across, its way.
    CHECK(flight.worm(2, 1).entity.block.speed_x.raw() > 0);
}

TEST_CASE("from control rules 3 the Kamikaze reaches swinging worms, from 8 jumping ones", "[kamikaze]") {
    struct Case {
        std::uint8_t rules;
        Layer layer;
        bool struck;
    };

    for (const Case& test : {Case{3, Layer::SWINGING_WORMS, true}, Case{2, Layer::SWINGING_WORMS, false},
                             Case{8, Layer::JUMPING_WORMS, true}, Case{7, Layer::JUMPING_WORMS, false}}) {
        CAPTURE(test.rules, test.layer);
        Sortie flight;
        flight.state.setup.control_rules = test.rules;
        EntityBlock& enemy = flight.place_worm(2, 1, 120, 100);
        enemy.layer = test.layer;
        flight.flying(100, 100);
        flight.tick();
        CHECK((enemy.speed_x.raw() > 0) == test.struck);
    }
}

TEST_CASE("a Kamikaze with a weapon past the table flies by the empty definition", "[kamikaze]") {
    Sortie flight;
    flight.pilot().block.weapon = 999;
    flight.enter();
    CHECK(flight.pilot().block.flight_ms == 0);
}

TEST_CASE("a Kamikaze that meets the landscape, leaves the map or is hurt explodes", "[kamikaze]") {
    struct Case {
        std::int32_t version;
        std::int32_t x;
        std::int32_t y;
        bool hurt;
        bool wall;
    };

    for (const Case& test :
         {Case{500, 100, 100, true, false}, Case{500, 100, 100, false, true}, Case{500, -600, 100, false, false},
          Case{500, 100, -600, false, false}, Case{500, 780, 100, false, false}, Case{59, 760, 100, false, false}}) {
        CAPTURE(test.version, test.x, test.y, test.hurt, test.wall);
        Sortie flight;
        flight.state.settings.logic_version = test.version;
        flight.flying(test.x, test.y);

        if (test.hurt) {
            flight.record(1, 1).pending_damage = 5;
        }

        if (test.wall) {
            flight.state.landscape.indestructible = true;
            flight.solid(100, 100, 101, 101);
        }

        flight.record(1, 1).health = 50;
        CHECK(flight.tick() == KamikazeFlight::GONE);
        CHECK(flight.gone());
        CHECK(flight.record(1, 1).health == 0);
        CHECK(flight.record(1, 1).control_state == WormState::DEAD);
    }

    // Just inside the map it flies on.
    Sortie inside;
    inside.flying(750, 100);
    CHECK(inside.tick() == KamikazeFlight::GOES_ON);
    Sortie old;
    old.state.settings.logic_version = 59;
    old.flying(740, 100);
    CHECK(old.tick() == KamikazeFlight::GOES_ON);
}

TEST_CASE("a Kamikaze's team picks a reaction as it explodes unless the team is passive", "[kamikaze]") {
    // The reaction is picked with the match's generator.
    std::array<std::uint32_t, 2> after{};

    for (const std::uint8_t passive : {std::uint8_t{0}, std::uint8_t{1}}) {
        Sortie flight;
        flight.state.settings.roster[0].passive = passive;
        flight.flying(-600, 100);
        flight.record(1, 1).health = 0;
        CHECK(flight.tick() == KamikazeFlight::GONE);
        after[passive] = flight.state.data.random.match_random;
    }

    CHECK(after[0] != after[1]);
}

TEST_CASE("from logic version 441 a Kamikaze out of flight cuts again where it is", "[kamikaze]") {
    for (const std::int32_t version : {441, 440}) {
        CAPTURE(version);
        Sortie flight;
        flight.state.settings.logic_version = version;
        // In the water, where meeting it does not stop the drowning.
        flight.flying(100, 210, 20);
        flight.solid(100, 210, 101, 211);
        CHECK(flight.tick() == KamikazeFlight::STOPS);
        CHECK(solid_at(flight.state, 100, 210) == (version < 441));
    }

    // In the water too: from 441 it explodes there instead of drowning.
    for (const std::int32_t version : {441, 440}) {
        CAPTURE(version);
        Sortie flight;
        flight.state.settings.logic_version = version;
        flight.state.landscape.indestructible = true;
        flight.flying(100, 210, 0);
        flight.solid(100, 210, 101, 211);
        CHECK(flight.tick() == (version >= 441 ? KamikazeFlight::GONE : KamikazeFlight::STOPS));
    }
}

TEST_CASE("a Kamikaze in the water drowns at its last speed", "[kamikaze]") {
    Sortie flight;
    flight.flying(100, 210);
    CHECK(flight.tick() == KamikazeFlight::STOPS);
    CHECK(state_of(flight.pilot()) == WormState::DROWNING);
    CHECK(flight.body().speed_x == Fixed::from_int(16));
    CHECK_FALSE(flight.gone());
}

TEST_CASE("the frame stops after a Kamikaze's, whether the worm drowns or is gone", "[kamikaze]") {
    Sortie drowning;
    drowning.flying(100, 210);
    // A team flag 4 draws a random number at the end of the frame, which a
    // Kamikaze into the water ends first.
    drowning.state.data.teams.teams[0].flags = 4;
    drowning.deliver(drowning.worm_id(1, 1), Message{.id = MessageId::FRAME});
    CHECK(state_of(drowning.pilot()) == WormState::DROWNING);
    CHECK(drowning.state.data.random.match_random == 0u);
    Sortie gone;
    gone.flying(-600, 100);
    gone.deliver(gone.worm_id(1, 1), Message{.id = MessageId::FRAME});
    CHECK(gone.gone());
}

TEST_CASE("the Kamikaze's strike queues the Fire Punch's impact at the worm", "[kamikaze]") {
    Sortie flight;
    flight.place_worm(2, 1, 120, 100);
    flight.flying(100, 100);
    flight.tick();
    const auto queued = flight.events.told<SoundQueued>();
    const auto impact = std::ranges::find_if(queued, [](const SoundQueued& sound) {
        return sound.sound == wh::ids::Sound{wh::ids::EffectSample::FIRE_PUNCH_IMPACT};
    });
    REQUIRE(impact != queued.end());
    CHECK(impact->priority == 3);
    CHECK(impact->source.object == flight.worm_id(1, 1));
}

// ---- the Suicide Bomber (state SUICIDE_BOMBER) ----

namespace {

// Team 1's worm at (100, 100) with the Suicide Bomber in hand: gas of 7, a
// blast of 30; the projectiles' listener (0, 25) takes the clouds.
class Bomber : public TestWorld {
public:
    Bomber() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        launcher = state.objects.add(root, listener);
        WeaponDef& weapon = state.setup.weapons[BOMBER_KIND];
        weapon.aim_style = AimStyle::IN_PLACE;
        weapon.type = std::to_underlying(InPlaceType::SUICIDE_BOMBER);
        weapon.options = 7;
        weapon.parameter = 30;
        place_worm(1, 1, 100, 100);
        place_worm(2, 1, 250, 20);
        worm(1, 1).block.weapon = BOMBER_KIND;
        worm(1, 1).entity.block.state = std::to_underlying(WormState::SUICIDE_BOMBER);
        record(1, 1).health = 40;
    }

    static constexpr auto BOMBER_KIND = static_cast<std::uint32_t>(Weapon::SUICIDE_BOMBER);
    ObjectId launcher = NO_OBJECT;

    bool tick() {
        bool gone = false;
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { gone = tick_suicide_bomber(worm(1, 1), delivery); });
        return gone;
    }

    std::size_t clouds() { return state.objects.at(launcher).children.slots().size(); }
};

}  // namespace

TEST_CASE("the Suicide Bomber waits for its animation, then gasses, explodes and is gone", "[kamikaze]") {
    Bomber bomber;
    bomber.worm(1, 1).animation.value = 0xFFFF;
    CHECK_FALSE(bomber.tick());
    CHECK(bomber.clouds() == 0);
    bomber.worm(1, 1).animation.value = 0x10000;
    const std::uint32_t before = bomber.state.data.random.match_random;
    CHECK(bomber.tick());
    CHECK(bomber.clouds() == 20);
    CHECK(bomber.state.objects.at(bomber.worm_id(1, 1)).removed);
    CHECK(bomber.record(1, 1).health == 0);
    CHECK(bomber.state.data.random.match_random != before);
    CHECK(bomber.state.unported.parts.empty());
}

TEST_CASE("a Suicide Bomber gone in its frame ends the worm's frame", "[kamikaze]") {
    Bomber bomber;
    bomber.worm(1, 1).animation.value = 0x10000;
    bomber.deliver(bomber.worm_id(1, 1), Message{.id = MessageId::FRAME});
    CHECK(bomber.state.objects.at(bomber.worm_id(1, 1)).removed);
    CHECK(bomber.clouds() == 20);
}

TEST_CASE("a Suicide Bomber with no health left spends none, on a passive team too", "[kamikaze]") {
    for (const bool passive : {false, true}) {
        CAPTURE(passive);
        Bomber bomber;
        bomber.worm(1, 1).animation.value = 0x10000;
        bomber.record(1, 1).health = 0;
        bomber.state.settings.roster[0].passive = passive ? 1 : 0;
        CHECK(bomber.tick());
        CHECK(bomber.record(1, 1).health == 0);
        CHECK(bomber.state.objects.at(bomber.worm_id(1, 1)).removed);
    }
}

TEST_CASE("a Suicide Bomber without its weapon or its launcher is reported", "[kamikaze]") {
    Bomber unarmed;
    unarmed.worm(1, 1).animation.value = 0x10000;
    unarmed.worm(1, 1).block.weapon = 0;
    CHECK_FALSE(unarmed.tick());
    CHECK(unarmed.state.unported.parts.size() == 1);
    Bomber alone;
    alone.worm(1, 1).animation.value = 0x10000;
    alone.state.objects.remove(alone.launcher);
    CHECK(alone.tick());
    CHECK_FALSE(alone.state.unported.parts.empty());
}
