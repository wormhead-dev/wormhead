// SPDX-License-Identifier: GPL-3.0-or-later
// Fires: the constructor and the match's fires, the frame's falling,
// burning, spreading and cooling, and the messages a fire answers.
#include <objects/fire.hh>
#include <weapons/weapon_settings.hh>
#include <world/line.hh>

#include <wh/math/random.hh>
#include <wh/math/wrapping.hh>
#include <wh/sim/messages/payload.hh>

#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr std::int32_t FULL_HEAT = 0xFFFF;

// Two teams of a worm on the 64 pixel test map, the fires' listener, room
// for four fires, and the four scorch marks one pixel each, landing 0..3
// pixels right of the fire.
struct Camp : TestWorld {
    Camp() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::FIRES)};
        fires = state.objects.add(root, listener);
        state.settings.logic_version = 500;
        state.settings.max_fires = 4;
        state.data.frame.water_level = 60;
        state.data.frame.movement_speed = 1;
        state.landscape.clip_right = 64;
        state.landscape.clip_bottom = 64;

        for (std::size_t size = 12; size < 16; ++size) {
            CollisionShape cut = testing::solid_shape(1, 1);
            cut.hot_x = 12 - static_cast<std::int32_t>(size);
            state.setup.landscape_cuts[size] = cut;
        }

        // The worms out of the way.
        place_worm(1, 1, 2, 2);
        place_worm(2, 1, 4, 2);
    }

    ObjectId fires = NO_OBJECT;

    ObjectId light(std::int32_t x, std::int32_t y, FireLaunch launch = still()) {
        launch.x = Fixed::from_int(x);
        launch.y = Fixed::from_int(y);
        return construct_fire(state, launch);
    }

    static FireLaunch still() {
        return FireLaunch{.x = {},
                          .y = {},
                          .speed_x = {},
                          .speed_y = {},
                          .spread_way = 0,
                          .unknown_1 = 0,
                          .damage = 7,
                          .lifetime_ms = 1000,
                          .spread_ms = 100,
                          .generations = 0,
                          .lasting = 0,
                          .team = 1};
    }

    FireBlock& fire(ObjectId id) { return state.objects.get<Fire>(id).block; }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload = {}) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }

    std::vector<ObjectId> live_fires() {
        std::vector<ObjectId> found;

        for (const auto& node : state.objects) {
            if (std::holds_alternative<Fire>(node.kind) && !node.removed) {
                found.push_back(node.id);
            }
        }

        return found;
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }

    // The match generator's next draw, without drawing it.
    std::uint32_t upcoming(std::size_t ahead = 0) {
        wh::math::MatchRandom random(state.data.random.match_random);
        std::uint32_t value = 0;

        for (std::size_t draw = 0; draw <= ahead; ++draw) {
            value = random.next(state.data.frame.frame);
        }

        return value;
    }

    std::uint32_t secondary_after(std::size_t draws) {
        wh::math::Lcg random(state.data.random.secondary_random);

        for (std::size_t draw = 0; draw < draws; ++draw) {
            random.next();
        }

        return random.state();
    }
};

Payload blast(std::int32_t x, std::int32_t y, std::int32_t strength, std::int32_t team) {
    return payload_of({1, Fixed::from_int(x).raw(), Fixed::from_int(y).raw(), 100, strength, 0, team});
}

}  // namespace

TEST_CASE("a fire starts at full heat under the fires' listener, cooling by its lifetime", "[fire]") {
    Camp camp;
    camp.state.data.frame.frame = 40;
    const std::uint32_t flicker = camp.upcoming(0);
    const std::uint32_t cooling = camp.upcoming(1);
    FireLaunch launch = Camp::still();
    launch.speed_x = Fixed::from_int(2);
    launch.speed_y = Fixed::from_int(-3);
    const ObjectId id = camp.light(10, 20, launch);
    CHECK(camp.state.objects.at(camp.fires).children.slots().back() == id);
    const FireBlock& fire = camp.fire(id);
    CHECK(fire.heat == FULL_HEAT);
    CHECK(fire.x == Fixed::from_int(10));
    CHECK(fire.y == Fixed::from_int(20));
    CHECK(fire.speed_x == Fixed::from_int(2));
    CHECK(fire.speed_y == Fixed::from_int(-3));
    CHECK(fire.flicker == static_cast<std::int32_t>(flicker & 0xFFFF));
    CHECK(fire.cooling == static_cast<std::int32_t>(cooling & 0xFFFF) / 500 + 65536000 / 50000);
    CHECK(fire.blown == 1);
    CHECK(fire.landed == 0);
    CHECK(fire.burning == 1);
    CHECK(fire.registered_frame == 40u);
    CHECK(fire.registry_slot == 0);
    CHECK(fire.spread_timer_ms == 0);
    CHECK(fire.launch.x == Fixed::from_int(10));
    CHECK(camp.state.transient.fires[0] == id);
}

TEST_CASE("the Flame Thrower throws a fire of its words from the worm's launch", "[fire]") {
    Camp camp;
    WeaponDef weapon{};
    change_weapon_settings<FlameSettings>(weapon, [](FlameSettings& flame) {
        flame.generations = 3;
        flame.spread_ms = 150;
        flame.lifetime_ms = 2000;
        flame.lasting = 1;
    });

    LaunchParams launch{};
    launch.team = 2;
    launch.worm = 1;
    launch.x = Fixed::from_int(10);
    launch.y = Fixed::from_int(20);
    launch.speed_x = Fixed::from_int(5);
    launch.speed_y = Fixed::from_int(-1);
    camp.call(camp.worm_id(2, 1), [&](auto&, MatchDelivery& delivery) { throw_flame(delivery, weapon, launch); });
    const std::vector<ObjectId> lit = camp.live_fires();
    REQUIRE(lit.size() == 1);
    CHECK(camp.fire(lit[0]).launch == FireLaunch{.x = Fixed::from_int(10),
                                                 .y = Fixed::from_int(20),
                                                 .speed_x = Fixed::from_int(5),
                                                 .speed_y = Fixed::from_int(-1),
                                                 .spread_way = 0,
                                                 .unknown_1 = 4,
                                                 .damage = 1,
                                                 .lifetime_ms = 2000,
                                                 .spread_ms = 150,
                                                 .generations = 3,
                                                 .lasting = 1,
                                                 .team = 2});
}

TEST_CASE("each fire keeps the low byte of the fires lit before it, to be drawn by", "[fire]") {
    Camp camp;
    camp.state.transient.fires_lit = 0x1FF;
    const ObjectId first = camp.light(10, 20, Camp::still());
    const ObjectId second = camp.light(12, 20, Camp::still());
    CHECK(camp.state.objects.get<Fire>(first).sprite_key == 0xFFu);
    CHECK(camp.state.objects.get<Fire>(second).sprite_key == 0u);
    CHECK(camp.state.transient.fires_lit == 0x201u);
}

TEST_CASE("a fire of no lifetime lasts 1 ms from logic version 52, and is an error before", "[fire]") {
    Camp camp;
    FireLaunch launch = Camp::still();
    launch.lifetime_ms = 0;
    const ObjectId id = camp.light(10, 20, launch);
    REQUIRE(id != NO_OBJECT);
    CHECK(camp.fire(id).launch.lifetime_ms == 1);
    CHECK(camp.fire(id).cooling >= 65536000 / 50);

    camp.state.settings.logic_version = 51;
    CHECK(camp.light(10, 20, launch) == NO_OBJECT);
    CHECK(camp.state.data.random.game_state == GameState::FAULT);
    CHECK(camp.live_fires().size() == 1);
}

TEST_CASE("a fire whose lifetime divides by zero, or without its listener, is reported", "[fire]") {
    Camp camp;
    FireLaunch launch = Camp::still();
    launch.lifetime_ms = std::numeric_limits<std::int32_t>::min();
    CHECK(camp.light(10, 20, launch) == NO_OBJECT);
    CHECK(camp.noted("a fire's lifetime dividing by zero"));

    TestWorld bare;
    CHECK(construct_fire(bare.state, Camp::still()) == NO_OBJECT);
    CHECK(std::ranges::find(bare.state.unported.parts, std::string_view{"a fire without its listener"}) !=
          bare.state.unported.parts.end());
}

TEST_CASE("the match keeps its fires in their slots; a new one past them puts the oldest out", "[fire]") {
    Camp camp;
    camp.solid(0, 21, 64, 64);
    std::array<ObjectId, 4> lit{};
    for (std::size_t at = 0; at < lit.size(); ++at) {
        camp.state.data.frame.frame = static_cast<std::uint32_t>(10 - at);
        lit[at] = camp.light(10, 20);
        CHECK(camp.fire(lit[at]).registry_slot == static_cast<std::int32_t>(at));
    }

    camp.state.data.frame.frame = 20;
    const ObjectId fifth = camp.light(10, 20);
    // The one lit at frame 7 was the oldest.
    CHECK(camp.gone(lit[3]));
    CHECK(camp.fire(fifth).registry_slot == 3);
    CHECK(camp.state.transient.fires[3] == fifth);
    // A fire that goes out frees its slot.
    camp.fire(lit[1]).heat = 1;
    camp.frame(lit[1]);
    CHECK(camp.gone(lit[1]));
    CHECK(camp.state.transient.fires[1] == NO_OBJECT);
}

TEST_CASE("a fire read from a stream finds its slot again; a removed one does not hold it", "[fire]") {
    Camp camp;
    const ObjectId first = camp.light(10, 20);
    const ObjectId second = camp.light(12, 20);
    camp.state.transient.fires.clear();
    camp.state.objects.remove(first);
    const ObjectId third = camp.light(14, 20);
    CHECK(camp.fire(second).registry_slot == 1);
    CHECK(camp.fire(third).registry_slot == 0);
}

TEST_CASE("a fire spreading in place of its oldest parent cools the parent from logic version 60", "[fire]") {
    Camp camp;
    camp.state.settings.max_fires = 1;
    FireLaunch launch = Camp::still();
    launch.generations = 2;
    launch.spread_ms = 20;
    const ObjectId parent = camp.light(30, 30, launch);
    camp.solid(0, 40, 64, 64);
    camp.fire(parent).y = Fixed::from_int(39);
    camp.frame(parent);
    // The child took the parent's place, and the parent went out.
    CHECK(camp.gone(parent));
    const auto fires = camp.live_fires();
    REQUIRE(fires.size() == 1);
    CHECK(camp.state.transient.fires[0] == fires[0]);

    // Its second fire spreads on.
    CHECK(camp.fire(fires[0]).launch.generations == 1);
    CHECK(camp.fire(fires[0]).heat == FULL_HEAT);
}

TEST_CASE("below logic version 60 a parent whose first fire takes its place goes out, and its second is given a frame",
          "[fire]") {
    for (const bool on_ground : {true, false}) {
        CAPTURE(on_ground);
        Camp camp;
        camp.state.settings.max_fires = 1;
        camp.state.settings.logic_version = 59;
        FireLaunch launch = Camp::still();
        launch.generations = 2;
        launch.spread_ms = 20;
        const ObjectId parent = camp.light(30, 30, launch);

        if (on_ground) {
            camp.solid(0, 40, 64, 64);
            camp.fire(parent).y = Fixed::from_int(39);
        }

        camp.frame(parent);
        CHECK(camp.gone(parent));
        const auto fires = camp.live_fires();
        REQUIRE(fires.size() == 1);
        CHECK(camp.state.transient.fires[0] == fires[0]);
        // The second fire's frame came as it was lit: it spreads no more,
        // and it cooled unless its parent moved.
        const Fire& second = camp.state.objects.get<Fire>(fires[0]);
        CHECK(second.spreading == -1);
        CHECK(second.block.spread_timer_ms == -1);
        CHECK(second.block.launch.generations == 0);
        CHECK(second.block.heat == (on_ground ? FULL_HEAT - second.block.cooling : FULL_HEAT));
    }
}

TEST_CASE("below logic version 60 a parent whose one fire takes its place is given a frame, unless in the water",
          "[fire]") {
    FireLaunch launch = Camp::still();
    launch.generations = 2;
    launch.spread_ms = 20;
    launch.spread_way = 1;

    Camp camp;
    camp.state.settings.max_fires = 1;
    camp.state.settings.logic_version = 59;
    camp.solid(0, 40, 64, 64);
    const ObjectId parent = camp.light(30, 39, launch);
    camp.frame(parent);
    // It stays, out of the match's fires, cooled by both frames.
    REQUIRE_FALSE(camp.gone(parent));
    const FireBlock& block = camp.fire(parent);
    CHECK(block.heat == FULL_HEAT - 2 * block.cooling);
    CHECK(block.spread_timer_ms == -1);
    CHECK(block.launch.generations == 0);
    CHECK(camp.state.objects.get<Fire>(parent).spreading == -1);
    const auto fires = camp.live_fires();
    REQUIRE(fires.size() == 2);
    CHECK(camp.state.transient.fires[0] == fires[1]);
    CHECK(camp.fire(fires[1]).launch.generations == 1);

    Camp wet;
    wet.state.settings.max_fires = 1;
    wet.state.settings.logic_version = 59;
    wet.state.data.frame.water_level = 30;
    wet.solid(0, 40, 64, 64);
    const ObjectId drowning = wet.light(30, 39, launch);
    wet.frame(drowning);
    // Its fire took its place; it went out in the water as its frame ended.
    CHECK(wet.gone(drowning));
    const auto lit = wet.live_fires();
    REQUIRE(lit.size() == 1);
    CHECK(wet.state.transient.fires[0] == lit[0]);
}

TEST_CASE("below logic version 60 a parent put out by the frame its spreading gives it is reported", "[fire]") {
    Camp camp;
    camp.state.settings.max_fires = 1;
    camp.state.settings.logic_version = 59;
    camp.solid(0, 40, 64, 64);
    FireLaunch launch = Camp::still();
    launch.generations = 2;
    launch.spread_ms = 20;
    launch.spread_way = 1;
    launch.lifetime_ms = 1;
    const ObjectId parent = camp.light(30, 39, launch);
    camp.frame(parent);
    CHECK(camp.gone(parent));
    CHECK(camp.noted("a fire put out by the frame its spreading gives it, which WA.exe reads on"));
}

TEST_CASE("a match keeping no fires reports the first", "[fire]") {
    Camp camp;
    camp.state.settings.max_fires = 0;
    camp.light(10, 20);
    CHECK(camp.noted("a fire with no room among the match's fires"));
}

TEST_CASE("a fire resting on the landscape stays and cools; a lasting one keeps its heat", "[fire]") {
    for (const std::int32_t lasting : {0, 1}) {
        Camp camp;
        camp.solid(0, 40, 64, 64);
        FireLaunch launch = Camp::still();
        launch.lasting = lasting;
        const ObjectId id = camp.light(30, 39, launch);
        camp.fire(id).blown = 0;
        const std::int32_t cooling = camp.fire(id).cooling;
        camp.frame(id);
        const FireBlock& fire = camp.fire(id);
        CHECK(fire.x == Fixed::from_int(30));
        CHECK(fire.y == Fixed::from_int(39));
        CHECK(fire.heat == (lasting != 0 ? FULL_HEAT : FULL_HEAT - cooling));
        // The draws of its sprite's shake.
        CHECK(fire.flicker == static_cast<std::uint16_t>(camp.fire(id).flicker));
        // The camera looks at a fire that does not last.
        CHECK(camp.state.transient.camera_focus.by_reason[6].used == (lasting == 0 ? 1 : 0));
    }
}

TEST_CASE("a fire in the air falls with twice the gravity and the wind, slowed to 0.9", "[fire]") {
    for (const std::int32_t version : {500, 400, 300}) {
        CAPTURE(version);
        Camp camp;
        camp.state.settings.logic_version = version;
        camp.state.world.water.gravity = 0x4000;
        camp.state.world.water.wind = 0x1000;
        const ObjectId id = camp.light(30, 10);
        camp.state.data.frame.frame = 3;
        const auto first = static_cast<std::int32_t>(camp.upcoming(0) & 0xFFFF);
        const auto second = static_cast<std::int32_t>(camp.upcoming(1) & 0xFFFF);
        camp.frame(id);
        const auto speed_x = static_cast<std::int32_t>((std::int64_t{58982} * (0x1000 + first - 0x8000)) >> 16);
        const auto speed_y = static_cast<std::int32_t>((std::int64_t{58982} * (0x8000 + second - 0x8000)) >> 16);
        const FireBlock& fire = camp.fire(id);
        CHECK(fire.speed_x.raw() == speed_x);
        CHECK(fire.speed_y.raw() == speed_y);
        // Moved along nearly all its speed; the steps never reach the whole.
        const std::int32_t last_step = version >= 487 ? 65500 : 0x10000 - (0x10000 % 655);
        CHECK(fire.x.raw() ==
              Fixed::from_int(30).raw() + static_cast<std::int32_t>((std::int64_t{last_step} * speed_x) >> 16));
        CHECK(fire.y.raw() ==
              Fixed::from_int(10).raw() + static_cast<std::int32_t>((std::int64_t{last_step} * speed_y) >> 16));
        // It moved, so it did not cool.
        CHECK(fire.heat == FULL_HEAT);
    }
}

TEST_CASE("a fast fire steps a pixel at a time from logic version 487; a slow one 1% of its speed", "[fire]") {
    for (const std::int32_t speed : {0x200000, 1, 0}) {
        CAPTURE(speed);
        Camp camp;
        FireLaunch launch = Camp::still();
        launch.speed_x = Fixed::from_raw(speed);
        const ObjectId id = camp.light(5, 10, launch);
        // A wall 20 pixels right of it.
        camp.solid(25, 0, 26, 64);
        camp.state.data.random.match_random = 0;
        camp.frame(id);
        const FireBlock& fire = camp.fire(id);

        if (speed == 0x200000) {
            // Stopped against the wall, at its last clear pixel.
            CHECK(fire.x.whole() == 24);
            CHECK(fire.landed == 1);
            CHECK(fire.speed_x == Fixed{});
        } else {
            CHECK(fire.landed == 0);
        }
    }
}

TEST_CASE("a fire landing on the landscape stops; one that does not move cools", "[fire]") {
    Camp camp;
    camp.solid(0, 12, 64, 64);
    FireLaunch launch = Camp::still();
    launch.speed_y = Fixed::from_int(1);
    const ObjectId id = camp.light(30, 10, launch);
    camp.state.world.water.gravity = 0x10000;
    camp.frame(id);
    const FireBlock& fire = camp.fire(id);
    CHECK(fire.y.whole() == 11);
    CHECK(fire.speed_x == Fixed{});
    CHECK(fire.speed_y == Fixed{});
}

TEST_CASE("a fire far out keeps its place at the edge of the numbers from logic version 392", "[fire]") {
    for (const auto& [version, x] : {std::pair{500, std::numeric_limits<std::int32_t>::max()},
                                     std::pair{500, std::numeric_limits<std::int32_t>::min()},
                                     std::pair{300, std::numeric_limits<std::int32_t>::min() + 0x7FFF}}) {
        CAPTURE(version, x);
        Camp camp;
        camp.state.settings.logic_version = version;
        FireLaunch launch = Camp::still();
        launch.speed_x = Fixed::from_raw(x > 0 ? 0x400000 : -0x400000);
        launch.speed_y = Fixed::from_raw(x > 0 ? 0x400000 : -0x400000);
        const ObjectId id = construct_fire(camp.state, launch);
        camp.fire(id).x = Fixed::from_raw(x);
        camp.fire(id).y = Fixed::from_raw(x);
        camp.state.data.random.match_random = 0;
        camp.frame(id);
        const FireBlock& fire = camp.fire(id);

        if (version >= 392) {
            CHECK(fire.x.raw() == x);
            CHECK(fire.y.raw() == x);
        } else {
            CHECK(fire.x.raw() > 0);
        }
    }
}

TEST_CASE("a fire puffs smoke as it cools; each puff is three effect draws", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    const ObjectId id = camp.light(30, 39);
    camp.fire(id).smoke = 0xFFFF;
    const std::uint32_t before = camp.state.data.random.secondary_random;
    const std::uint32_t after = camp.secondary_after(3);
    camp.frame(id);
    CHECK(camp.state.data.random.secondary_random == after);
    CHECK(camp.fire(id).smoke == 0xFFFF + 1310 - 0x10000);
    // The puff is told from where the fire is, with the generator before it.
    CHECK(camp.events.told<FireSmoked>() == std::vector{FireSmoked{.x = camp.fire(id).x,
                                                                   .y = camp.fire(id).y,
                                                                   .kind = FireSmoke::BURNING,
                                                                   .count = 1,
                                                                   .secondary_random = before}});
}

TEST_CASE("a fire burns the first worm in reach, pushing it, and rests a while", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    FireLaunch launch = Camp::still();
    launch.team = 2;
    const ObjectId id = camp.light(30, 39, launch);
    camp.place_worm(1, 1, 33, 36);
    camp.state.data.frame.frame = 1;
    camp.frame(id);
    CHECK(camp.worm(1, 1).block.recent_hits == 7);
    // A puff of the burning, and none of the fire's own this frame.
    const std::vector<FireSmoked> smoked = camp.events.told<FireSmoked>();
    REQUIRE(smoked.size() == 1);
    CHECK(smoked[0].kind == FireSmoke::BURNING_SOMETHING);
    CHECK(smoked[0].count == 1);
    CHECK(camp.fire(id).hurt_cooldown_ms >= 100);
    CHECK(camp.fire(id).hurt_cooldown_ms < 228);
    // Resting, it burns nothing.
    camp.worm(1, 1).block.struck_this_frame = 0;
    camp.frame(id);
    CHECK(camp.worm(1, 1).block.recent_hits == 7);
}

TEST_CASE("a fire burns nothing on one frame in sixteen, out of reach, or once it no longer burns", "[fire]") {
    struct Case {
        std::uint32_t frame;
        std::int32_t worm_x;
        std::int32_t worm_y;
        std::int32_t burning;
        bool burns;
    };

    for (const Case& test : {Case{16, 33, 36, 1, false}, Case{1, 60, 36, 1, false}, Case{1, 30, 10, 1, false},
                             Case{1, 33, 36, 0, false}, Case{2, 33, 36, 1, true}}) {
        CAPTURE(test.frame, test.worm_x, test.worm_y, test.burning);
        Camp camp;
        camp.solid(0, 40, 64, 64);
        const ObjectId id = camp.light(30, 39);
        camp.fire(id).burning = test.burning;
        camp.place_worm(2, 1, test.worm_x, test.worm_y);
        camp.state.data.frame.frame = test.frame;
        camp.frame(id);
        CHECK((camp.worm(2, 1).block.recent_hits != 0) == test.burns);
    }
}

TEST_CASE("a fire passes over a worm its team's phasing lets through", "[fire]") {
    struct Case {
        std::uint32_t worm_team;
        std::int32_t fire_team;
        std::uint8_t friendly;
        std::uint8_t enemy;
        bool burns;
    };

    for (const Case& test : {Case{1, 1, 2, 0, false}, Case{1, 1, 1, 2, true}, Case{2, 1, 0, 2, false},
                             Case{2, 1, 2, 1, true}, Case{2, 0, 2, 2, true}}) {
        CAPTURE(test.worm_team, test.fire_team, test.friendly, test.enemy);
        Camp camp;
        camp.solid(0, 40, 64, 64);
        camp.state.settings.friendly_phasing = static_cast<Phasing>(test.friendly);
        camp.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy);
        FireLaunch launch = Camp::still();
        launch.team = test.fire_team;
        const ObjectId id = camp.light(30, 39, launch);
        camp.place_worm(test.worm_team, 1, 33, 36);
        camp.state.data.frame.frame = 1;
        camp.frame(id);
        CHECK((camp.worm(test.worm_team, 1).block.recent_hits != 0) == test.burns);
    }
}

TEST_CASE("a lasting fire loses heat by what it burns", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    camp.state.settings.fire_burn_cooling = 3;
    FireLaunch launch = Camp::still();
    launch.lasting = 1;
    const ObjectId id = camp.light(30, 39, launch);
    camp.place_worm(2, 1, 33, 36);
    camp.state.data.frame.frame = 1;
    const std::int32_t cooling = camp.fire(id).cooling;
    camp.frame(id);
    CHECK(camp.fire(id).heat == FULL_HEAT - 3 * cooling);
}

TEST_CASE("a fire's burn rest runs down 20 ms a frame", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    const ObjectId id = camp.light(30, 39);
    camp.fire(id).hurt_cooldown_ms = 30;
    camp.frame(id);
    CHECK(camp.fire(id).hurt_cooldown_ms == 10);
    camp.frame(id);
    CHECK(camp.fire(id).hurt_cooldown_ms == 0);
}

TEST_CASE("a hot fire spreads at its time into fires of a generation fewer, both ways", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    FireLaunch launch = Camp::still();
    launch.generations = 3;
    launch.spread_ms = 40;
    const ObjectId id = camp.light(30, 39, launch);
    camp.frame(id);
    CHECK(camp.fire(id).spread_timer_ms == 20);
    CHECK(camp.live_fires().size() == 1);
    camp.frame(id);
    const auto fires = camp.live_fires();
    REQUIRE(fires.size() == 3);
    CHECK(camp.fire(id).spread_timer_ms == -1);
    CHECK(camp.fire(id).launch.generations == 0);
    const FireBlock& left = camp.fire(fires[1]);
    const FireBlock& right = camp.fire(fires[2]);
    CHECK(left.launch.generations == 2);
    CHECK(left.launch.spread_way == -1);
    CHECK(left.x.whole() <= 27);
    CHECK(left.x.whole() >= 24);
    CHECK(right.launch.spread_way == 1);
    CHECK(right.x.whole() > left.x.whole());
    CHECK(left.y.whole() == 39);
}

TEST_CASE("a fire spreading one way climbs a wall, or turns back from a high one", "[fire]") {
    for (const std::int32_t wall_top : {36, 30}) {
        CAPTURE(wall_top);
        Camp camp;
        camp.solid(0, 40, 64, 64);
        camp.solid(31, wall_top, 64, 40);
        FireLaunch launch = Camp::still();
        launch.generations = 1;
        launch.spread_ms = 20;
        launch.spread_way = 1;
        const ObjectId id = camp.light(30, 39, launch);
        camp.frame(id);
        const auto fires = camp.live_fires();
        REQUIRE(fires.size() == 2);
        const FireBlock& child = camp.fire(fires[1]);

        if (wall_top == 36) {
            CHECK(child.y.whole() == 35);
            CHECK(child.launch.spread_way == 1);
        } else {
            // It starts where its parent is, spreading back.
            CHECK(child.x == camp.fire(id).x);
            CHECK(child.launch.spread_way == -1);
        }
    }
}

TEST_CASE("a fire spreading off the numbers' edge is held at the last pixel from logic version 392", "[fire]") {
    for (const auto& [version, way] : {std::pair{500, 1}, std::pair{500, -1}, std::pair{300, -1}}) {
        CAPTURE(version, way);
        Camp camp;
        camp.state.settings.logic_version = version;
        FireLaunch launch = Camp::still();
        launch.generations = 1;
        launch.spread_ms = 20;
        launch.spread_way = way;
        const ObjectId id = construct_fire(camp.state, launch);
        FireBlock& fire = camp.fire(id);
        fire.x = Fixed::from_raw(way > 0 ? 0x7FFF0000 : static_cast<std::int32_t>(0x80000000U));
        // Before logic version 392 the drift would wrap a fire at the very top.
        fire.y = Fixed::from_raw(static_cast<std::int32_t>(version >= 392 ? 0x80000000U : 0x800A0000U));
        fire.speed_x = Fixed{};
        fire.speed_y = Fixed{};
        camp.state.data.random.match_random = 0;
        camp.frame(id);
        const auto fires = camp.live_fires();
        REQUIRE(fires.size() == 2);
        const FireBlock& child = camp.fire(fires[1]);

        if (version >= 392) {
            CHECK(child.x.whole() == (way > 0 ? 0x7FFF : -0x8000));
            CHECK(child.y.whole() == -0x8000);
        } else {
            // Unheld, its pixel wraps to the other edge.
            CHECK(child.x.whole() >= 0x7FFA);
        }
    }
}

TEST_CASE("a cool fire, or one without generations, does not spread", "[fire]") {
    for (const auto& [heat, generations] : {std::pair{6552, 3}, std::pair{FULL_HEAT, 0}}) {
        Camp camp;
        camp.solid(0, 40, 64, 64);
        FireLaunch launch = Camp::still();
        launch.generations = generations;
        const ObjectId id = camp.light(30, 39, launch);
        camp.fire(id).heat = heat;
        camp.frame(id);
        CHECK(camp.fire(id).spread_timer_ms == 0);
    }
}

TEST_CASE("a fire goes out with its heat, and in the water in a burst of steam", "[fire]") {
    Camp camp;
    const ObjectId cold = camp.light(30, 10);
    camp.fire(cold).heat = 0;
    camp.state.world.water.gravity = 0;
    camp.frame(cold);
    CHECK(camp.gone(cold));

    FireLaunch launch = Camp::still();
    launch.generations = 2;
    launch.lasting = 1;
    const ObjectId wet = camp.light(30, 61, launch);
    camp.fire(wet).spread_timer_ms = -1;
    const std::uint32_t random = camp.state.data.random.secondary_random;
    camp.frame(wet);
    CHECK(camp.gone(wet));
    // Twelve puffs of steam: four for each generation and four more, three
    // draws each (and one more for the drift's smoke).
    CHECK(camp.state.data.random.secondary_random != random);
    const std::vector<FireSmoked> steam = camp.events.told<FireSmoked>();
    REQUIRE_FALSE(steam.empty());
    CHECK(steam.back().kind == FireSmoke::STEAM);
    CHECK(steam.back().count == 12);
    // Of a generation below none, no steam.
    Camp below;
    launch.generations = -1;
    const ObjectId spent = below.light(30, 61, launch);
    below.fire(spent).spread_timer_ms = -1;
    below.frame(spent);
    CHECK(below.gone(spent));
    CHECK(std::ranges::none_of(below.events.told<FireSmoked>(),
                               [](const FireSmoked& puffs) { return puffs.kind == FireSmoke::STEAM; }));
}

TEST_CASE("a fire scorches the landscape when its heat adds up, the hotter the larger", "[fire]") {
    for (const auto& [heat, shift] :
         {std::pair{0xC000, 0}, std::pair{0x8000, 1}, std::pair{0x4000, 2}, std::pair{0x3FFF, 3}}) {
        CAPTURE(heat);
        Camp camp;
        camp.solid(0, 40, 64, 64);
        const ObjectId id = camp.light(20, 39);
        FireBlock& fire = camp.fire(id);
        fire.blown = 0;
        fire.landed = 1;
        // Its heat after this frame's cooling, adding up to 1.0 exactly.
        fire.heat = heat + fire.cooling;
        fire.scorch = 0x10000 - heat / 40;
        camp.solid(20, 39, 24, 40);
        camp.frame(id);
        // The landscape under the fire's own pixel row, `shift` right of it.
        CHECK_FALSE(landscape_solid(camp.state, 20 + shift, 39));
        CHECK(camp.fire(id).scorch < 0x10000);
    }
}

TEST_CASE("a fire thrown onto the landscape scorches it at once; a lasting fire or a spent one does not", "[fire]") {
    for (const auto& [lasting, burning] : {std::pair{0, 1}, std::pair{1, 1}, std::pair{0, 0}}) {
        CAPTURE(lasting, burning);
        Camp camp;
        camp.solid(0, 40, 64, 64);
        FireLaunch launch = Camp::still();
        launch.lasting = lasting;
        const ObjectId id = camp.light(20, 39, launch);
        FireBlock& fire = camp.fire(id);
        fire.landed = 1;
        fire.burning = burning;
        camp.solid(20, 39, 21, 40);
        camp.frame(id);
        const bool scorched = !landscape_solid(camp.state, 20, 39);
        CHECK(scorched == (lasting == 0 && burning != 0));
        CHECK(camp.fire(id).blown == 0);
    }
}

TEST_CASE("a thrown fire settles once it slows below 5.0", "[fire]") {
    for (const std::int32_t speed : {0x50000, 0x4FFFF}) {
        Camp camp;
        const ObjectId id = camp.light(30, 30);
        camp.state.world.water.gravity = 0;
        camp.state.data.random.match_random = 0;
        FireBlock& fire = camp.fire(id);
        fire.speed_x = Fixed::from_raw(speed);
        camp.frame(id);
        CHECK(camp.fire(id).blown ==
              (std::abs(camp.fire(id).speed_x.raw()) + std::abs(camp.fire(id).speed_y.raw()) >= 0x50000 ? 1 : 0));
    }
}

TEST_CASE("a fire stops burning at the round's end; a lasting one cools at each turn's end", "[fire]") {
    Camp camp;
    camp.state.settings.fire_turn_cooling = 0x1000;
    const ObjectId plain = camp.light(30, 30);
    camp.send(plain, MessageId::ROUND_OVER);
    CHECK(camp.fire(plain).burning == 0);
    camp.send(plain, MessageId::TURN_OVER);
    CHECK(camp.fire(plain).heat == FULL_HEAT);

    FireLaunch launch = Camp::still();
    launch.lasting = 1;
    const ObjectId lasting = camp.light(30, 30, launch);
    camp.send(lasting, MessageId::TURN_OVER);
    CHECK(camp.fire(lasting).heat == FULL_HEAT - 0x1000);
    camp.state.settings.fire_turn_cooling = -0x2000;
    camp.send(lasting, MessageId::TURN_OVER);
    CHECK(camp.fire(lasting).heat == FULL_HEAT);
    camp.send(lasting, MessageId::RENDER);
    CHECK(camp.fire(lasting).heat == FULL_HEAT);
}

TEST_CASE("an explosion within reach heats a fire and throws it away", "[fire]") {
    for (const std::int32_t version : {500, 400}) {
        CAPTURE(version);
        Camp camp;
        camp.state.settings.logic_version = version;
        const ObjectId id = camp.light(30, 30);
        FireBlock& fire = camp.fire(id);
        fire.heat = 0x8000;
        fire.blown = 0;
        fire.landed = 1;
        camp.send(id, MessageId::EXPLOSION, blast(20, 30, 50, 0));
        // Reach (50 + 1) * 4 pixels; 10 pixels away: (194 / 204) of 50 is 47.
        const auto share = static_cast<std::int32_t>(
            (std::int64_t{wh::math::fixed_divide((51 << 18) - (10 << 16), 51 << 18).value()} * 50) >> 16);
        CHECK(fire.heat == 0x8000 + (share << 16) / 100);
        CHECK(fire.speed_x.raw() == share * 0x10000 / 2);
        CHECK(fire.speed_y == Fixed{});
        CHECK(fire.blown == 1);
        CHECK(fire.landed == 0);
        camp.send(id, MessageId::EXPLOSION, blast(20, 30, 50, 0));
        CHECK(fire.heat == FULL_HEAT);
    }
}

TEST_CASE("an explosion out of reach, at its very place or of no reach leaves a fire alone", "[fire]") {
    for (const auto& [x, strength] : {std::pair{-200, 50}, std::pair{30, 50}, std::pair{20, -1}}) {
        CAPTURE(x, strength);
        Camp camp;
        const ObjectId id = camp.light(30, 30);
        camp.fire(id).heat = 0x8000;
        camp.send(id, MessageId::EXPLOSION, blast(x, 30, strength, 0));
        CHECK(camp.fire(id).heat == 0x8000);
    }
}

TEST_CASE("an explosion's distance saturates from logic version 427", "[fire]") {
    const auto [fire_x, blast_x] = GENERATE(std::pair{std::numeric_limits<std::int32_t>::min(), 0x10000},
                                            std::pair{0x7FFF0000, -0x10000}, std::pair{0, 0x7FFF0000});
    Camp camp;
    const ObjectId id = camp.light(0, 0);
    FireBlock& fire = camp.fire(id);
    fire.x = Fixed::from_raw(fire_x);
    fire.heat = 0x8000;
    camp.send(id, MessageId::EXPLOSION, payload_of({1, blast_x, Fixed::from_int(0).raw(), 100, 0x1FFE, 0, 0}));
    // Far beyond any reach: nothing.
    CHECK(fire.heat == 0x8000);
}

TEST_CASE("with enemies phasing and allies not, only an allied explosion reaches a fire", "[fire]") {
    struct Case {
        std::int32_t version;
        std::int32_t blast_team;
        std::int32_t fire_team;
        std::uint8_t friendly;
        std::uint8_t enemy;
        bool heated;
    };

    for (const Case& test : {Case{500, 2, 1, 0, 3, false}, Case{500, 1, 1, 0, 3, true}, Case{307, 2, 1, 0, 3, true},
                             Case{500, 0, 1, 0, 3, true}, Case{500, 2, 0, 0, 3, true}, Case{500, 2, 1, 0, 2, true},
                             Case{500, 2, 1, 3, 3, true}}) {
        CAPTURE(test.version, test.blast_team, test.fire_team, test.friendly, test.enemy);
        Camp camp;
        camp.state.settings.logic_version = test.version;
        camp.state.settings.friendly_phasing = static_cast<Phasing>(test.friendly);
        camp.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy);
        FireLaunch launch = Camp::still();
        launch.team = test.fire_team;
        const ObjectId id = camp.light(30, 30, launch);
        camp.fire(id).heat = 0x8000;
        camp.send(id, MessageId::EXPLOSION, blast(20, 30, 50, test.blast_team));
        CHECK((camp.fire(id).heat != 0x8000) == test.heated);
    }
}

TEST_CASE("a shot's fire fragments make one falling fire of the shot's words", "[fire]") {
    Camp camp;
    const std::array<std::int32_t, 7> fragments{2, 0, 9, 150, 3000, 1, 0};
    throw_fire_fragments(camp.state, Fixed::from_int(12), Fixed::from_int(14), fragments, 2);
    const auto fires = camp.live_fires();
    REQUIRE(fires.size() == 1);
    const FireLaunch& launch = camp.fire(fires[0]).launch;
    CHECK(launch == FireLaunch{.x = Fixed::from_int(12),
                               .y = Fixed::from_int(14),
                               .speed_x = {},
                               .speed_y = Fixed::from_int(4),
                               .spread_way = 0,
                               .unknown_1 = 8,
                               .damage = 1,
                               .lifetime_ms = 3000,
                               .spread_ms = 150,
                               .generations = 4,
                               .lasting = 1,
                               .team = 2});
}

TEST_CASE("four fires fly from a burst drum or crate to the four diagonals", "[fire]") {
    Camp camp;
    camp.state.settings.max_fires = 8;
    throw_fires_to_corners(camp.state, Fixed::from_int(12), Fixed::from_int(14), 5000, 15, 1);
    const auto fires = camp.live_fires();
    REQUIRE(fires.size() == 4);
    const std::array<std::pair<std::int32_t, std::int32_t>, 4> ways{
        {{-0x80000, -0x80000}, {0x80000, -0x80000}, {-0x80000, 0x80000}, {0x80000, 0x80000}}};

    for (std::size_t at = 0; at < fires.size(); ++at) {
        const FireLaunch& launch = camp.fire(fires[at]).launch;
        CHECK(launch.speed_x.raw() == ways[at].first);
        CHECK(launch.speed_y.raw() == ways[at].second);
        CHECK(launch.lifetime_ms == 5000);
        CHECK(launch.generations == 15);
        CHECK(launch.spread_ms == 100);
        CHECK(launch.unknown_1 == 4);
        CHECK(launch.team == 1);
    }
}

TEST_CASE("the oldest fire is the first of the earliest frame", "[fire]") {
    Camp camp;
    camp.solid(0, 21, 64, 64);
    std::array<ObjectId, 4> lit{};
    for (std::size_t at = 0; at < lit.size(); ++at) {
        camp.state.data.frame.frame = static_cast<std::uint32_t>(at / 2);
        lit[at] = camp.light(10, 20);
    }

    camp.state.data.frame.frame = 20;
    camp.light(10, 20);
    CHECK(camp.gone(lit[0]));
    CHECK_FALSE(camp.gone(lit[1]));
}

TEST_CASE("a fire whose slot is past the match's fires holds none", "[fire]") {
    Camp camp;
    camp.solid(0, 21, 64, 64);
    const ObjectId stray = camp.light(10, 20);
    camp.fire(stray).registry_slot = 10;
    camp.state.transient.fires.clear();
    const ObjectId next = camp.light(12, 20);
    CHECK(camp.fire(next).registry_slot == 0);
    camp.fire(stray).heat = 1;
    camp.frame(stray);
    CHECK(camp.gone(stray));
    CHECK(camp.state.transient.fires[0] == next);
}

TEST_CASE("a fire whose speed and draws cancel stays where it is", "[fire]") {
    Camp camp;
    camp.state.data.frame.frame = 5;
    const ObjectId id = camp.light(30, 30);
    const auto first = static_cast<std::int32_t>(camp.upcoming(0) & 0xFFFF);
    const auto second = static_cast<std::int32_t>(camp.upcoming(1) & 0xFFFF);
    FireBlock& fire = camp.fire(id);
    fire.speed_x = Fixed::from_raw(0x8000 - first);
    fire.speed_y = Fixed::from_raw(0x8000 - second);
    camp.frame(id);
    CHECK(camp.fire(id).x == Fixed::from_int(30));
    CHECK(camp.fire(id).y == Fixed::from_int(30));
    CHECK(camp.fire(id).speed_x == Fixed{});
    // It did not move, so it cooled.
    CHECK(camp.fire(id).heat == FULL_HEAT - camp.fire(id).cooling);
}

TEST_CASE("a fire moving left and up adds its steps without saturating", "[fire]") {
    Camp camp;
    FireLaunch launch = Camp::still();
    launch.speed_x = Fixed::from_int(-3);
    launch.speed_y = Fixed::from_int(-3);
    const ObjectId id = construct_fire(camp.state, launch);
    camp.fire(id).x = Fixed::from_int(-100);
    camp.fire(id).y = Fixed::from_int(-100);
    camp.frame(id);
    CHECK(camp.fire(id).x.whole() < -100);
    CHECK(camp.fire(id).y.whole() < -100);
}

TEST_CASE("a fire burns an empty slot of the world's list no worse, and an entity of no team regardless", "[fire]") {
    Camp camp;
    camp.solid(0, 40, 64, 64);
    camp.solid(28, 30, 33, 31);
    FireLaunch launch = Camp::still();
    launch.team = 1;
    const ObjectId id = camp.light(30, 29, launch);
    camp.state.world.entities.empty_slot(camp.worm_id(1, 1));
    // A drum of nobody's below the ledge.
    const ObjectId drum = camp.add_stone(30, 45, layer_bit(Layer::LANDSCAPE), Layer::OIL_DRUMS);
    camp.state.data.frame.frame = 1;
    camp.frame(id);
    CHECK(camp.fire(id).hurt_cooldown_ms >= 100);
    // Pushed down and away: below the fire, the push points down.
    CHECK(camp.entity(drum).speed_y.raw() > 0);
}

TEST_CASE("an explosion's distance on either side of the numbers", "[fire]") {
    for (const auto& [fire_x, blast_x] :
         {std::pair{-0x100000, 0x100000}, std::pair{0x100000, -0x100000}, std::pair{-0x100000, -0x300000}}) {
        CAPTURE(fire_x, blast_x);
        Camp camp;
        const ObjectId id = camp.light(0, 30);
        camp.fire(id).x = Fixed::from_raw(fire_x);
        camp.fire(id).heat = 0x8000;
        camp.send(id, MessageId::EXPLOSION, payload_of({1, blast_x, Fixed::from_int(30).raw(), 100, 50, 0, 0}));
        CHECK(camp.fire(id).heat > 0x8000);
        CHECK((camp.fire(id).speed_x.raw() < 0) == (fire_x < blast_x));
    }
}

TEST_CASE("a fire whose sideways speed and draw cancel falls straight down", "[fire]") {
    Camp camp;
    camp.state.data.frame.frame = 5;
    const ObjectId id = camp.light(30, 30);
    const auto first = static_cast<std::int32_t>(camp.upcoming(0) & 0xFFFF);
    FireBlock& fire = camp.fire(id);
    fire.speed_x = Fixed::from_raw(0x8000 - first);
    fire.speed_y = Fixed::from_int(2);
    camp.frame(id);
    CHECK(camp.fire(id).x == Fixed::from_int(30));
    CHECK(camp.fire(id).y.whole() > 30);
}

TEST_CASE("a fire going out in the water sizzles where it was", "[fire]") {
    Camp camp;
    FireLaunch launch = Camp::still();
    launch.lasting = 1;
    const ObjectId wet = camp.light(30, 61, launch);
    camp.fire(wet).spread_timer_ms = -1;
    camp.frame(wet);
    const auto queued = camp.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::SIZZLE});
    CHECK(queued[0].priority == 1);
    CHECK(queued[0].source.from == Heard::POINT);
    CHECK(queued[0].source.y.whole() >= 60);  // where it met the water
    // Going out with its heat it is silent.
    Camp dry;
    const ObjectId cold = dry.light(30, 10);
    dry.fire(cold).heat = 0;
    dry.frame(cold);
    CHECK(dry.events.told<SoundQueued>().empty());
}
