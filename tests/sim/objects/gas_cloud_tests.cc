// SPDX-License-Identifier: GPL-3.0-or-later
// Gas clouds (objects/gas_cloud.cc): the constructor, the frame and the
// poison.
#include <objects/gas_cloud.hh>

#include <wh/math/random.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::px;

namespace {

// Teams 1 and 2 with a worm each; a cloud of poison 5 of team 2 at (20, 20)
// under the manager.
struct Smog : TestWorld {
    Smog() : TestWorld({1, 1}) {
        state.data.random.match_random = 0x1234;
        state.data.frame.frame = 0x405;
        cloud_id = construct_gas_cloud(state, root, px(20), px(20), 5, 2);
    }

    ObjectId cloud_id = NO_OBJECT;

    GasCloudBlock& cloud() { return state.objects.get<GasCloud>(cloud_id).block; }

    bool gone() { return state.objects.at(cloud_id).removed; }

    void frame() { deliver(cloud_id, Message{.id = MessageId::FRAME}); }

    // The match generator's next draw, as the cloud would make it.
    std::uint32_t next_draw(std::uint32_t& random) const {
        wh::math::MatchRandom generator(random);
        const std::uint32_t value = generator.next(state.data.frame.frame);
        random = generator.state();
        return value;
    }
};

std::int32_t jitter(std::uint32_t draw) { return static_cast<std::int32_t>(static_cast<std::uint16_t>(draw)) - 0x8000; }

}  // namespace

TEST_CASE("a gas cloud starts still, under its owner, fading at a drawn rate", "[gas cloud]") {
    Smog smog;
    CHECK(smog.state.objects.at(smog.root).children.slots().back() == smog.cloud_id);
    const GasCloudBlock& cloud = smog.cloud();
    CHECK(cloud.strength == 5);
    CHECK(cloud.team == 2);
    CHECK(cloud.x == px(20));
    CHECK(cloud.speed_x.raw() == 0);
    CHECK(cloud.age == 0);
    std::uint32_t random = 0x1234;
    const std::uint32_t draw = smog.next_draw(random);
    CHECK(cloud.ageing == static_cast<std::int32_t>(static_cast<std::uint16_t>(draw)) / 200 + 983);
    CHECK(smog.state.data.random.match_random == random);
    CHECK(cloud.sprite == 0x200260);
    CHECK(cloud.sprite_frame == 0x70005);
    CHECK(cloud.smallest == 1);
    CHECK(cloud.largest == 23);
    CHECK(cloud.drag.raw() == 0xF333);
    CHECK(cloud.rise.raw() == -9830);
}

TEST_CASE("a gas cloud drifts with the wind and two draws, rises, and keeps some of its speed", "[gas cloud]") {
    for (const bool mirrored : {false, true}) {
        CAPTURE(mirrored);
        Smog smog;
        smog.state.setup.mirrored_scatter = mirrored ? 1 : 0;
        smog.state.world.water.wind = 0x100;
        GasCloudBlock& cloud = smog.cloud();
        cloud.speed_x = px(1);
        cloud.speed_y = px(2);
        std::uint32_t random = smog.state.data.random.match_random;
        const std::uint32_t first = smog.next_draw(random);
        const std::uint32_t second = smog.next_draw(random);
        smog.frame();
        CHECK(cloud.x == px(21));
        CHECK(cloud.y == px(22));
        const Fixed drag = mirrored ? Fixed::from_raw(0x10000 - 0xF333) : Fixed::from_raw(0xF333);
        CHECK(cloud.speed_x == drag * (px(1) + Fixed::from_raw((jitter(first) + 0x100) / 2)));
        CHECK(cloud.speed_y == drag * (px(2) + Fixed::from_raw(-9830) + Fixed::from_raw(jitter(second) / 2)));
        CHECK(cloud.age == cloud.ageing);
        CHECK(smog.state.data.frame.physics_countdown == 50);
    }
}

TEST_CASE("from logic version 84 to 131 a gas cloud rises before it moves", "[gas cloud]") {
    for (const std::int32_t version : {83, 84, 131, 132}) {
        CAPTURE(version);
        Smog smog;
        smog.state.settings.logic_version = version;
        smog.frame();
        const bool first = version >= 84 && version < 132;
        CHECK(smog.cloud().y == px(20) + (first ? Fixed::from_raw(-9830) : Fixed{}));
    }
}

TEST_CASE("a gas cloud fades away once its age reaches 1.0", "[gas cloud]") {
    Smog smog;
    smog.cloud().ageing = 0x100;
    smog.cloud().age = 0xFF00;
    smog.frame();
    CHECK(smog.gone());
    CHECK(smog.state.data.frame.physics_countdown == 0);
}

TEST_CASE("every eleventh frame a gas cloud poisons the worms within its reach", "[gas cloud]") {
    struct Case {
        std::uint32_t frame;
        std::int32_t worm_x;
        bool poisoned;
    };

    // Its reach at age 0 is 1 + 12 pixels, across plus down.
    for (const Case& test : {Case{22, 30, true}, Case{22, 31, true}, Case{22, 32, false}, Case{21, 30, false}}) {
        CAPTURE(test.frame, test.worm_x);
        Smog smog;
        smog.state.data.frame.frame = test.frame;
        smog.cloud().ageing = 0;
        Worm& worm = smog.worm(1, 1);
        worm.entity.block.x = px(test.worm_x);
        worm.entity.block.y = px(22);
        smog.frame();
        CHECK((worm.block.poisoned_by != 0) == test.poisoned);
    }

    // Only worms are poisoned.
    Smog smog;
    smog.state.data.frame.frame = 22;
    const ObjectId stone = smog.add_stone(20, 20);
    smog.frame();
    CHECK(smog.entity(stone).x == px(20));
    // A slot emptied in the world's list is passed by.
    Smog emptied;
    emptied.state.data.frame.frame = 22;
    destroy_entity(emptied.state, emptied.add_stone(20, 20));
    emptied.frame();
    CHECK_FALSE(emptied.gone());
}

TEST_CASE("a gas cloud takes no other message", "[gas cloud]") {
    Smog smog;
    smog.deliver(smog.cloud_id, Message{.id = MessageId::RENDER});
    CHECK(smog.cloud().x == px(20));
}
