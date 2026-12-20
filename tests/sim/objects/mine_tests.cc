// SPDX-License-Identifier: GPL-3.0-or-later
// Mines: the constructor's placement and the match's list of mines, the
// frame's arming, the check for worms in reach, the fuse and the dud, the
// messages it takes and its entity slots.
#include <objects/mine.hh>
#include <world/entities.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>
#include <wh/sim/state/realtime.hh>

#include <support/raw_payload.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;

namespace {

constexpr std::int32_t FRICTION = 0x1234;

// A mine armed at once that any worm within 48 pixels sets off, with a three
// second fuse and an explosion of 50.
MineSettings armed() {
    return MineSettings{.trigger_radius = 48,
                        .arm_ms = 0,
                        .target_layers = 0x3C,
                        .fuse_ms = 3000,
                        .unknown_1 = 0,
                        .unknown_2 = 100,
                        .strength = 50,
                        .unknown_3 = 0};
}

MineLaunch at(std::int32_t x, std::int32_t y, std::int32_t team = 0) {
    return MineLaunch{.team = team,
                      .worm = 0,
                      .x = Fixed::from_int(x),
                      .y = Fixed::from_int(y),
                      .speed_x = {},
                      .speed_y = {},
                      .shot = {}};
}

// Teams 1 and 2 (worms at (130, 500) and (230, 500)) on the 64 pixel square
// test map, four entity handles free and room for four mines.
struct Minefield : TestWorld {
    Minefield() : TestWorld({1, 1}) {
        for (std::uint32_t slot = 0; slot < 4; ++slot) {
            state.data.handles.free_slots[slot] = 9 + slot;
        }

        state.data.handles.free_slot_count = 4;
        state.settings.max_mines = 4;
        state.settings.entity_friction = FRICTION;
        state.settings.logic_version = 500;
    }

    ObjectId lay(const MineLaunch& launch, const MineSettings& settings = armed(), bool settle = false,
                 bool never_dud = false) {
        return construct_mine(state, root, settings, launch, settle, never_dud);
    }

    Mine& mine(ObjectId id) { return state.objects.get<Mine>(id); }

    MineBlock& block(ObjectId id) { return mine(id).block; }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }

    // The mine's next frame checks for worms in reach (on frame 0, at rest).
    void ready_to_check(ObjectId id) { block(id).check_phase = 0x10000 - 6554; }

    // A mine of team 1 counting its fuse down beside team 1's worm.
    ObjectId set_off_near_worm(std::int32_t fuse_ms) {
        const ObjectId id = lay(at(130, 510, 1));
        block(id).set_off = 1;
        block(id).fuse_ms = fuse_ms;
        return id;
    }
};

}  // namespace

TEST_CASE("a mine joins the world under its owner with its weapon's settings", "[mine]") {
    Minefield field;
    field.state.data.frame.frame = 13;
    MineSettings settings = armed();
    settings.arm_ms = 1000;
    MineLaunch launch = at(20, 10, 2);
    launch.speed_x = Fixed::from_raw(0x1234);
    launch.speed_y = Fixed::from_raw(-0x5678);
    const ObjectId id = field.lay(launch, settings);
    CHECK(field.state.objects.at(field.root).children.slots().back() == id);
    CHECK(field.state.world.layers[std::to_underlying(Layer::MINES)].index_of(id) == 0u);
    const Mine& mine = field.mine(id);
    const MineBlock& block = mine.block;
    CHECK(block.settings == settings);
    CHECK(block.launch == launch);
    CHECK(block.handle_slot == 12);
    CHECK(block.proximity_on == 1);
    CHECK(block.strength == 50);
    CHECK(block.trigger_radius == 48);
    CHECK(block.target_layers == 0x3Cu);
    CHECK(block.fuse_ms == 3000);
    CHECK(block.arm_ms == 1000);
    CHECK(block.fuse_quarter == 12);
    CHECK(block.never_dud == 0);
    CHECK(block.check_phase == 3 * 6554);
    CHECK(block.registry_slot == 0);
    CHECK(block.registered_frame == 13);
    CHECK(field.state.transient.mines == std::vector<ObjectId>{id, NO_OBJECT, NO_OBJECT, NO_OBJECT});
    const EntityBlock& entity = mine.entity.block;
    CHECK(entity.layer == Layer::MINES);
    CHECK(entity.shape == 2u);
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(10));
    CHECK(entity.speed_x == launch.speed_x);
    CHECK(entity.speed_y == launch.speed_y);
    CHECK(entity.collides_with == 0x421846u);
    // ((x + y) / 256 & 0xFFFF) / 20 + 0.8.
    CHECK(entity.buoyancy.raw() == ((30 << 16) / 256 & 0xFFFF) / 20 + 0xCCCC);
    CHECK(entity.bounce_x == Fixed::from_raw(0x9999));
    CHECK(entity.bounce_y == Fixed::from_raw(0x9999));
    CHECK(entity.mass == Fixed::from_int(1));
    CHECK(entity.targetable == 1u);
    // Still arming it rubs nothing and does not step past walls.
    CHECK(entity.friction == Fixed());
    CHECK(entity.steps_past_walls == 0);
}

TEST_CASE("a mine armed at once or once it rests rubs with the scheme's friction", "[mine]") {
    for (const std::int32_t arm_ms : {0, -1}) {
        INFO("arming " << arm_ms);
        Minefield field;
        MineSettings settings = armed();
        settings.arm_ms = arm_ms;
        const ObjectId id = field.lay(at(20, 10), settings);
        CHECK(field.mine(id).entity.block.friction == Fixed::from_raw(FRICTION));
        CHECK(field.mine(id).entity.block.steps_past_walls == 1);
        CHECK(field.block(id).arm_ms == arm_ms);
    }
}

TEST_CASE("the control rules add the swinging and floating worms to what a mine collides with", "[mine]") {
    for (const auto& [rules, layers] : {std::pair{std::uint8_t{1}, 0x421846u}, std::pair{std::uint8_t{2}, 0x421866u},
                                        std::pair{std::uint8_t{8}, 0x421876u}}) {
        Minefield field;
        field.state.setup.control_rules = rules;
        CHECK(field.mine(field.lay(at(20, 10))).entity.block.collides_with == layers);
    }
}

TEST_CASE("a settled mine drops to the ground below and tilts with it", "[mine]") {
    Minefield field;

    // A slope rising to the right under x = 20: its top at y 40 - (x - 10).
    for (std::int32_t x = 10; x < 30; ++x) {
        field.solid(x, 40 - (x - 10), x + 1, 64);
    }

    const ObjectId id = field.lay(at(20, 5), armed(), true);
    const EntityBlock& entity = field.mine(id).entity.block;
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(29));
    CHECK(entity.resting == 0);
    CHECK(entity.angle != 0u);
}

TEST_CASE("a settled mine over nothing drops to the water and keeps its angle", "[mine]") {
    Minefield field;
    field.state.data.frame.water_level = 40;
    const ObjectId id = field.lay(at(20, 5), armed(), true);
    const EntityBlock& entity = field.mine(id).entity.block;
    CHECK(entity.y == Fixed::from_int(39));
    CHECK(entity.angle == 0u);
}

TEST_CASE("a new mine past the match's room takes the place of the oldest, which goes", "[mine]") {
    Minefield field;
    field.state.settings.max_mines = 2;
    field.state.data.frame.frame = 5;
    const ObjectId first = field.lay(at(10, 10));
    field.state.data.frame.frame = 3;
    const ObjectId second = field.lay(at(20, 10));
    field.state.data.frame.frame = 7;
    const ObjectId third = field.lay(at(30, 10));
    CHECK_FALSE(field.gone(first));
    CHECK(field.gone(second));
    CHECK(field.state.transient.mines == std::vector<ObjectId>{first, third});
    CHECK(field.block(third).registry_slot == 1);
    CHECK(field.block(third).registered_frame == 7);
    // The gone mine's handle went back.
    CHECK(field.state.data.handles.free_slot_count == 2u);
}

TEST_CASE("an oldest mine pushed out as the match runs stops its own sound as it goes", "[mine]") {
    Minefield field;
    field.state.settings.max_mines = 1;
    const ObjectId first = field.lay(at(10, 10));
    field.state.data.frame.frame = 1;
    ObjectId second = NO_OBJECT;
    field.events.events.clear();
    field.with_delivery([&](MatchDelivery& delivery) {
        second = construct_mine(delivery, field.root, armed(), at(20, 10), false, false);
    });
    CHECK(field.gone(first));
    CHECK_FALSE(field.gone(second));
    CHECK(field.events.told<SoundStopped>() ==
          std::vector{SoundStopped{.slot = {.owner = first, .field = ENTITY_SOUND_FIELD}}});
}

TEST_CASE("the oldest mine is the one with the earliest frame, wherever it is", "[mine]") {
    Minefield field;
    field.state.settings.max_mines = 2;
    field.state.data.frame.frame = 3;
    const ObjectId first = field.lay(at(10, 10));
    field.state.data.frame.frame = 5;
    const ObjectId second = field.lay(at(20, 10));
    const ObjectId third = field.lay(at(30, 10));
    CHECK(field.gone(first));
    CHECK(field.state.transient.mines == std::vector<ObjectId>{third, second});
}

TEST_CASE("a match without room for mines is not ported", "[mine]") {
    Minefield field;
    field.state.settings.max_mines = 0;
    const ObjectId id = field.lay(at(10, 10));
    CHECK(field.noted("a mine with no room among the match's mines"));
    CHECK_FALSE(field.gone(id));
}

TEST_CASE("a match read from a stream finds its mines' places again from their blocks", "[mine]") {
    Minefield field;
    const ObjectId kept = field.lay(at(10, 10));
    const ObjectId lost = field.lay(at(20, 10));
    const ObjectId far = field.lay(at(30, 10));
    field.block(kept).registry_slot = 2;
    field.block(far).registry_slot = 9;  // past the room: left out
    field.with_delivery([&](MatchDelivery& delivery) { destroy_mine(delivery, lost); });
    field.state.transient.mines.clear();
    const ObjectId fresh = field.lay(at(40, 10));
    CHECK(field.state.transient.mines == std::vector<ObjectId>{fresh, NO_OBJECT, kept, NO_OBJECT});
}

TEST_CASE("a mine leaves its place among the match's mines only if it holds it", "[mine]") {
    Minefield field;
    const ObjectId first = field.lay(at(10, 10));
    const ObjectId second = field.lay(at(20, 10));
    field.block(second).registry_slot = 0;  // pointing at the first's place
    field.with_delivery([&](MatchDelivery& delivery) { destroy_mine(delivery, second); });
    CHECK(field.state.transient.mines[0] == first);
    field.block(first).registry_slot = 7;  // past the room
    field.with_delivery([&](MatchDelivery& delivery) { destroy_mine(delivery, first); });
    CHECK(field.state.transient.mines[0] == first);
    CHECK(field.gone(first));
}

TEST_CASE("below logic version 29 a mine checks every so many frames by its speed", "[mine]") {
    struct Case {
        std::int32_t speed;
        std::uint32_t frame;
        bool checks;
    };

    // At rest every tenth frame; at 2.5 pixels a frame or more every frame.
    for (const Case& test : {Case{0, 20, true}, Case{0, 21, false}, Case{0x28000, 21, true}}) {
        INFO("speed " << test.speed << " frame " << test.frame);
        Minefield field;
        field.state.settings.logic_version = 28;
        field.state.data.frame.frame = test.frame;
        const ObjectId id = field.lay(at(130, 510));
        field.mine(id).entity.block.speed_x = Fixed::from_raw(test.speed);
        field.frame(id);
        CHECK(field.block(id).set_off == (test.checks ? 1 : 0));
    }
}

TEST_CASE("a mine's check phase grows with its speed and is pulled at rest to the frame's tenth", "[mine]") {
    struct Case {
        std::int32_t speed;
        std::int32_t phase;
        std::uint32_t frame;
        std::int32_t after;
    };

    for (const Case& test : {// Moving fast: a whole check a frame.
                             Case{0x30000, 100, 0, 100},
                             // Moving at 1.0: 1 / (4 * 1.5) + 1 raw.
                             Case{0x10000, 0, 0, 10923},
                             // At rest, landing on the frame's tenth.
                             Case{0, 2 * 6554, 3, 3 * 6554},
                             // At rest, behind by more than 1311: pulled 1311 on.
                             Case{0, 0, 4, 6554 + 1311},
                             // The same the other way round the turn.
                             Case{0, 0, 9, 6554 + 1311},
                             // At rest, just ahead: set to the tenth.
                             Case{0, 2 * 6554 + 100, 3, 3 * 6554}}) {
        INFO("speed " << test.speed << " phase " << test.phase << " frame " << test.frame);
        Minefield field;
        const ObjectId id = field.lay(at(10, 10));
        field.state.data.frame.frame = test.frame;
        field.block(id).check_phase = test.phase;
        field.mine(id).entity.block.speed_y = Fixed::from_raw(test.speed);
        field.frame(id);
        CHECK(field.block(id).check_phase == test.after);
    }
}

TEST_CASE("a mine arms by its delay, or once it rests when the delay is negative", "[mine]") {
    Minefield field;
    MineSettings settings = armed();
    settings.arm_ms = 40;
    const ObjectId timed = field.lay(at(10, 10), settings);
    field.frame(timed);
    CHECK(field.block(timed).arm_ms == 20);
    CHECK(field.mine(timed).entity.block.steps_past_walls == 0);
    field.frame(timed);
    CHECK(field.block(timed).arm_ms == 0);
    CHECK(field.mine(timed).entity.block.friction == Fixed::from_raw(FRICTION));
    CHECK(field.mine(timed).entity.block.steps_past_walls == 1);

    settings.arm_ms = -1;
    const ObjectId resting = field.lay(at(20, 10), settings);
    field.mine(resting).entity.block.speed_x = Fixed::from_raw(1);
    field.frame(resting);
    CHECK(field.block(resting).arm_ms == -1);
    field.mine(resting).entity.block.speed_x = {};
    field.mine(resting).entity.block.drowned = 1;  // physically active, though still
    field.frame(resting);
    CHECK(field.block(resting).arm_ms == -1);
    field.mine(resting).entity.block.drowned = 0;
    field.frame(resting);
    CHECK(field.block(resting).arm_ms == 0);
}

TEST_CASE("a worm within reach sets the mine off: the turn's snapshot is due and the fuse runs", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(130, 510));
    field.ready_to_check(id);
    field.frame(id);
    CHECK(field.block(id).set_off == 1);
    CHECK(field.block(id).fuse_quarter == 12);
    CHECK(field.state.transient.sync.ready == 1u);
    CHECK(field.block(id).launch.team == 0);
    CHECK(field.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a taken snapshot or a replay keeps the setting-off from making a snapshot due", "[mine]") {
    for (const bool replaying : {false, true}) {
        Minefield field;

        if (replaying) {
            field.state.transient.sync.replaying = 1;
        } else {
            field.state.transient.sync.snapshot_taken = 1;
        }

        const ObjectId id = field.lay(at(130, 510));
        field.ready_to_check(id);
        field.frame(id);
        CHECK(field.block(id).set_off == 1);
        CHECK(field.state.transient.sync.ready == 0u);
    }
}

TEST_CASE("nothing in reach, on its target layers, sets a mine off", "[mine]") {
    Minefield field;
    MineSettings settings = armed();
    settings.target_layers = layer_bit(Layer::MOVING_WORMS);
    const ObjectId other_layers = field.lay(at(130, 510), settings);
    const ObjectId far = field.lay(at(130, 600));
    // A hole in the world's list (an entity that left) is passed over.
    field.state.world.entities.empty_slot(field.landscape);
    field.ready_to_check(other_layers);
    field.ready_to_check(far);
    field.frame(other_layers);
    field.frame(far);
    CHECK(field.block(other_layers).set_off == 0);
    CHECK(field.block(far).set_off == 0);
}

TEST_CASE("a mine under water, between checks or with its proximity off is not set off", "[mine]") {
    for (int test = 0; test < 3; ++test) {
        INFO("case " << test);
        Minefield field;
        const ObjectId id = field.lay(at(130, 510));

        // Case 1 is left between checks.
        if (test != 1) {
            field.ready_to_check(id);
        }

        if (test == 0) {
            field.mine(id).entity.block.drowned = 1;
        }

        if (test == 2) {
            field.block(id).proximity_on = 0;
        }

        field.frame(id);
        CHECK(field.block(id).set_off == 0);
    }
}

TEST_CASE("a mine senses no worm in a hidden move", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(130, 510));
    field.ready_to_check(id);
    field.manager().turn.team = 1;
    enable_realtime(field.state, RealtimeRule{.mode = RealtimeMode::HIDDEN_MOVE, .finish = {}});
    field.state.realtime.value().phase = HiddenPhase::MOVE;
    field.frame(id);
    CHECK(field.block(id).set_off == 0);
}

TEST_CASE("a mine of nobody's takes the team of the worm that set it off when the sides phase", "[mine]") {
    struct Case {
        std::int32_t version;
        std::uint8_t friendly;
        std::uint8_t enemy;
        bool takes;
    };

    for (const Case& test : {Case{486, 3, 0, true}, Case{486, 0, 3, true}, Case{486, 0, 0, false},
                             Case{485, 3, 0, true}, Case{485, 3, 3, false}, Case{485, 0, 0, false}}) {
        INFO("version " << test.version << " phasing " << int{test.friendly} << ", " << int{test.enemy});
        Minefield field;
        field.state.settings.logic_version = test.version;
        field.state.settings.friendly_phasing = static_cast<Phasing>(test.friendly);
        field.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy);
        const ObjectId id = field.lay(at(130, 510));
        field.ready_to_check(id);
        field.frame(id);
        CHECK(field.block(id).launch.team == (test.takes ? 1 : 0));
    }

    // A mine with a team keeps it.
    Minefield field;
    field.state.settings.friendly_phasing = Phasing::DAMAGE;
    const ObjectId id = field.lay(at(130, 510, 2));
    field.ready_to_check(id);
    field.frame(id);
    CHECK(field.block(id).launch.team == 2);
}

TEST_CASE("a mine whose fuse is left to chance draws it when it is set off", "[mine]") {
    Minefield field;
    MineSettings settings = armed();
    settings.fuse_ms = -1;
    const ObjectId id = field.lay(at(130, 510), settings);
    field.ready_to_check(id);
    wh::math::MatchRandom random(field.state.data.random.match_random);
    const std::uint32_t draw = random.next(field.state.data.frame.frame);
    field.frame(id);
    CHECK(field.block(id).fuse_ms == static_cast<std::int32_t>(draw % 3000));
    CHECK(field.block(id).fuse_quarter == field.block(id).fuse_ms / 250);
}

TEST_CASE("a set-off mine counts its fuse down 20 ms a frame, unless under water", "[mine]") {
    Minefield field;
    const ObjectId id = field.set_off_near_worm(1000);
    field.frame(id);
    CHECK(field.block(id).fuse_ms == 980);
    CHECK(field.block(id).fuse_quarter == 3);
    field.mine(id).entity.block.drowned = 1;
    field.frame(id);
    CHECK(field.block(id).fuse_ms == 980);
}

TEST_CASE("at the end of its fuse a mine explodes, unless the dud bag makes it a dud", "[mine]") {
    struct Case {
        bool dud_mines;
        bool never_dud;
        bool held;
        bool near;    // a worm within twice its strength and 10
        std::uint32_t token;
        bool explodes;
    };

    for (const Case& test : {Case{true, false, false, true, 1, false}, Case{false, false, false, true, 1, true},
                             Case{true, true, false, true, 1, true}, Case{true, false, true, true, 1, true},
                             Case{true, false, false, false, 1, true}, Case{true, false, false, true, 0, true}}) {
        INFO("dud mines " << test.dud_mines << " never dud " << test.never_dud << " held " << test.held << " near "
                          << test.near << " token " << test.token);
        Minefield field;
        field.state.settings.dud_mines = test.dud_mines;
        field.state.settings.logic_version = 31;
        ShuffleBag& bag = field.state.data.random.bags[0];
        bag.entries[0] = test.token;
        bag.remaining = 1;
        const ObjectId id = field.lay(at(130, test.near ? 510 : 700), armed(), false, test.never_dud);
        field.block(id).set_off = 1;
        field.block(id).fuse_ms = 20;
        field.block(id).struck = test.held ? 1 : 0;
        const std::uint32_t secondary = field.state.data.random.secondary_random;
        field.frame(id);
        CHECK(field.gone(id) == test.explodes);
        CHECK(field.events.told<DudSmoked>().size() == (test.explodes ? 0U : 1U));

        if (!test.explodes) {
            CHECK(field.events.told<DudSmoked>() == std::vector{DudSmoked{.x = Fixed::from_int(130),
                                                                          .y = Fixed::from_int(test.near ? 510 : 700),
                                                                          .secondary_random = secondary}});
            const MineBlock& block = field.block(id);
            CHECK(block.dud == 1);
            CHECK(block.set_off == 0);
            CHECK(block.fuse_ms == 0);
            CHECK(block.trigger_radius == -1);
            wh::math::Lcg smoke(secondary);

            for (int draw = 0; draw < 30; ++draw) {
                smoke.next();
            }

            CHECK(field.state.data.random.secondary_random == smoke.state());
        }
    }
}

TEST_CASE("below logic version 31 a dud keeps a reach of 0", "[mine]") {
    Minefield field;
    field.state.settings.dud_mines = true;
    field.state.settings.logic_version = 30;
    ShuffleBag& bag = field.state.data.random.bags[0];
    bag.entries[0] = 1;
    bag.remaining = 1;
    const ObjectId id = field.set_off_near_worm(20);
    field.frame(id);
    CHECK(field.block(id).trigger_radius == 0);
}

TEST_CASE("a mine below the map's bottom is gone without exploding", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(10, 10));
    field.mine(id).entity.block.y = Fixed::from_int(1000);
    field.frame(id);
    CHECK(field.gone(id));
    CHECK(field.state.transient.mines[0] == NO_OBJECT);
}

TEST_CASE("a mine that moves, counts down or still arms keeps the physics running", "[mine]") {
    for (int test = 0; test < 4; ++test) {
        INFO("case " << test);
        Minefield field;
        MineSettings settings = armed();
        settings.arm_ms = test == 2 ? 100 : 0;
        const ObjectId id = field.lay(at(10, 10), settings);

        if (test == 0) {
            field.mine(id).entity.block.speed_x = Fixed::from_raw(1);
        }

        if (test == 1) {
            field.block(id).set_off = 1;
        }

        field.frame(id);
        CHECK(field.state.data.frame.physics_countdown == (test == 3 ? 0 : 12));
        // The camera looks at it then, as a weapon.
        const auto& weapon_box = field.state.transient.camera_focus.by_reason[5];
        CHECK(weapon_box.used == (test == 3 ? 0 : 1));
    }
}

TEST_CASE("a mine under water bubbles and sinks through everything but the water", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(10, 10));
    field.mine(id).entity.block.drowned = 1;
    field.block(id).bubble_phase = 0xC000;
    const std::uint32_t secondary = field.state.data.random.secondary_random;
    field.frame(id);
    // The camera looks at it sunk.
    CHECK(field.state.transient.camera_focus.by_reason[10].used == 1);
    CHECK(field.block(id).bubble_phase == 0u);
    CHECK(field.block(id).sunk == 1);
    CHECK(field.mine(id).entity.block.collides_with == layer_bit(Layer::WATER));
    wh::math::Lcg bubble(secondary);
    bubble.next();
    CHECK(field.state.data.random.secondary_random == bubble.state());
    CHECK(field.events.told<BubbleReleased>() ==
          std::vector{BubbleReleased{.x = field.mine(id).entity.block.x,
                                     .y = field.mine(id).entity.block.y,
                                     .sizing = BubbleSizing::HIGH_QUARTER,
                                     .water_line = field.state.data.frame.water_level,
                                     .secondary_random = secondary}});
    // Sunk already, its layers stay.
    field.mine(id).entity.block.collides_with = 1;
    field.frame(id);
    CHECK(field.mine(id).entity.block.collides_with == 1u);
}

TEST_CASE("a mine remembers it floats while it does", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(10, 10));
    field.mine(id).entity.block.halve_impulse = 1;
    field.frame(id);
    CHECK(field.block(id).floating == 1);
    field.frame(id);
    CHECK(field.block(id).floating == 1);
    field.mine(id).entity.block.halve_impulse = 0;
    field.frame(id);
    CHECK(field.block(id).floating == 0);
}

TEST_CASE("a mine at rest clears its unknown flag; one with an entity state explodes", "[mine]") {
    Minefield field;
    const ObjectId resting = field.lay(at(10, 10));
    field.block(resting).struck = 1;
    field.frame(resting);
    CHECK(field.block(resting).struck == 0);
    const ObjectId moving = field.lay(at(20, 10));
    field.block(moving).struck = 1;
    field.mine(moving).entity.block.speed_x = Fixed::from_raw(1);
    field.frame(moving);
    CHECK(field.block(moving).struck == 1);
    field.mine(moving).entity.block.state = 1;
    field.frame(moving);
    CHECK(field.gone(moving));
}

TEST_CASE("the round's end turns a mine's fuse and proximity off", "[mine]") {
    Minefield field;
    const ObjectId id = field.set_off_near_worm(1000);
    field.deliver(id, Message{.id = MessageId::ROUND_OVER});
    CHECK(field.block(id).set_off == 0);
    CHECK(field.block(id).proximity_on == 0);
    // Drawing is nothing to the simulation.
    field.deliver(id, Message{.id = MessageId::RENDER});
    CHECK(field.block(id).fuse_ms == 1000);
}

TEST_CASE("an explosion of a side that phases through a mine leaves it alone", "[mine]") {
    struct Case {
        std::int32_t blast_team;
        std::int32_t mine_team;
        std::uint8_t friendly;
        std::uint8_t enemy;
        bool pushed;
    };

    for (const Case& test : {Case{0, 1, 3, 3, true}, Case{1, 0, 3, 3, true}, Case{1, 1, 3, 0, false},
                             Case{2, 1, 0, 3, false}, Case{2, 1, 3, 2, true}}) {
        INFO("blast " << test.blast_team << " mine " << test.mine_team);
        Minefield field;
        field.state.settings.friendly_phasing = static_cast<Phasing>(test.friendly);
        field.state.settings.enemy_phasing = static_cast<Phasing>(test.enemy);
        const ObjectId id = field.lay(at(20, 20, test.mine_team));
        field.send(id, MessageId::EXPLOSION,
                   payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, 0, test.blast_team}));
        CHECK((field.mine(id).entity.block.speed_y.raw() < 0) == test.pushed);
    }
}

TEST_CASE("an arming mine takes the scheme's friction when an explosion or a strike reaches it", "[mine]") {
    for (const auto& [version, rubs] : {std::pair{61, true}, std::pair{60, false}}) {
        for (const MessageId id : {MessageId::EXPLOSION, MessageId::PUSH}) {
            Minefield field;
            field.state.settings.logic_version = version;
            MineSettings settings = armed();
            settings.arm_ms = 100;
            const ObjectId mine = field.lay(at(20, 20), settings);
            field.send(mine, id, payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 0, 0, 0, 0}));
            CHECK((field.mine(mine).entity.block.friction == Fixed::from_raw(FRICTION)) == rubs);
        }
    }

    // An armed mine's friction stays as it is.
    Minefield field;
    const ObjectId mine = field.lay(at(20, 20));
    field.mine(mine).entity.block.friction = Fixed::from_raw(5);
    field.send(mine, MessageId::PUSH, payload_of({1, 0, 0, 0, 0, 0, 0}));
    CHECK(field.mine(mine).entity.block.friction == Fixed::from_raw(5));
}

TEST_CASE("a mine never reports an explosion; before logic version 78 it clears the sender's word 5", "[mine]") {
    for (const auto& [version, cleared] : {std::pair{77, true}, std::pair{78, false}}) {
        Minefield field;
        field.state.settings.logic_version = version;
        const ObjectId id = field.lay(at(20, 20));
        Payload words = payload_of({1, Fixed::from_int(20).raw(), Fixed::from_int(30).raw(), 100, 50, 1, 0});
        field.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
        CHECK(words[5] == (cleared ? 0 : 1));
        CHECK(field.state.unported.parts.empty());
    }
}

TEST_CASE("a strike of a side that phases through a mine leaves it alone", "[mine]") {
    Minefield field;
    field.state.settings.friendly_phasing = Phasing::DAMAGE;
    const ObjectId id = field.lay(at(20, 20, 1));
    const Push strike{.kind = PushKind::DRILL, .x = {}, .y = {}, .dx = 0x10000, .dy = 0, .damage = 0, .team = 1};
    field.send(id, MessageId::PUSH, encode(strike));
    CHECK(field.mine(id).entity.block.speed_x == Fixed());
    field.state.settings.friendly_phasing = Phasing::NONE;
    field.send(id, MessageId::PUSH, encode(strike));
    CHECK(field.mine(id).entity.block.speed_x == Fixed::from_int(1));
}

TEST_CASE("other messages reach a mine as any entity", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(20, 20));
    field.deliver(id, Message{.id = MessageId::ANNOUNCE});
    CHECK_FALSE(field.gone(id));
}

TEST_CASE("a mine's slots: the friction before a hit, a moving dud going off, a push", "[mine]") {
    Minefield field;
    MineSettings settings = armed();
    settings.arm_ms = 100;
    const ObjectId id = field.lay(at(20, 20, 2), settings);
    const ObjectId other = field.lay(at(21, 20));
    field.with_delivery([&](MatchDelivery& delivery) { respond_to_hit(delivery, id, other, HitSide::RIGHT); });
    CHECK(field.mine(id).entity.block.friction == Fixed::from_raw(FRICTION));
    field.with_delivery([&](MatchDelivery& delivery) { push(delivery, id, Fixed::from_int(1), Fixed::from_int(2)); });
    CHECK(field.mine(id).entity.block.speed_x == Fixed::from_int(1));
    CHECK(field.mine(id).entity.block.speed_y == Fixed::from_int(2));

    for (const auto& [held, dud, explodes] :
         {std::tuple{1, 1, true}, std::tuple{1, 0, false}, std::tuple{0, 1, false}}) {
        field.block(id).struck = held;
        field.block(id).dud = dud;
        field.mine(id).entity.block.state = 0;
        field.with_delivery(
            [&](MatchDelivery& delivery) { std::ignore = confirm_hit(delivery, id, other, HitSide::DOWN); });
        CHECK((field.mine(id).entity.block.state == 1) == explodes);
    }

    CHECK(owner_team(field.state, id) == 2);
}

TEST_CASE("a mine that hits something clinks in its own slot, a fifth as loud as its speed", "[mine]") {
    const auto clinks = [](std::int32_t speed_x, std::int32_t speed_y, std::int32_t quake_shake) {
        Minefield field;
        const ObjectId id = field.lay(at(20, 20));
        const ObjectId other = field.lay(at(21, 20));
        field.state.data.random.quake_shake = quake_shake;
        field.mine(id).entity.block.speed_x = Fixed::from_raw(speed_x);
        field.mine(id).entity.block.speed_y = Fixed::from_raw(speed_y);
        field.with_delivery(
            [&](MatchDelivery& delivery) { std::ignore = confirm_hit(delivery, id, other, HitSide::RIGHT); });
        return field.events.told<SoundStarted>();
    };
    const auto started = clinks(-0x30000, 0x2000E, 0);
    REQUIRE(started.size() == 1);
    CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::MINE_IMPACT});
    // 0x5000E / 5, rounded toward zero.
    CHECK(started[0].volume.raw() == 0x10002);
    CHECK(started[0].priority == 0);
    CHECK(started[0].slot.field == ENTITY_SOUND_FIELD);
    // Too slow to be heard (under 5 raw), or while an earthquake shakes the
    // map, it is quiet.
    CHECK(clinks(4, 0, 0).empty());
    CHECK(clinks(0x10000, 0, 8).empty());
}

TEST_CASE("a mine set off chirps its arming at priority 5, heard from it", "[mine]") {
    Minefield field;
    const ObjectId id = field.lay(at(130, 510));
    field.ready_to_check(id);
    field.frame(id);
    const auto queued = field.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::MINE_ARM});
    CHECK(queued[0].priority == 5);
    CHECK(queued[0].source.from == Heard::OBJECT);
    CHECK(queued[0].source.object == id);
}

TEST_CASE("a burning fuse ticks each new quarter second", "[mine]") {
    Minefield field;
    const ObjectId id = field.set_off_near_worm(1000);
    field.block(id).fuse_quarter = 4;
    field.frame(id);  // 980: a new quarter
    field.frame(id);  // 960: the same
    const auto queued = field.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::MINE_TICK});
}

TEST_CASE("a dud fizzles an octave up", "[mine]") {
    Minefield field;
    field.state.settings.dud_mines = true;
    ShuffleBag& bag = field.state.data.random.bags[0];
    bag.entries[0] = 1;
    bag.remaining = 1;
    const ObjectId id = field.set_off_near_worm(20);
    field.frame(id);
    REQUIRE(field.block(id).dud == 1);
    const auto queued = field.events.told<SoundQueued>();
    REQUIRE(queued.size() == 1);
    CHECK(queued[0].sound == wh::ids::Sound{wh::ids::EffectSample::MINE_DUD});
    CHECK(queued[0].pitch.raw() == 0x20000);
    CHECK(queued[0].volume.raw() == 0x10000);
}

TEST_CASE("a mine that starts to float splashes if it fell in faster than a pixel a frame", "[mine]") {
    for (const std::int32_t speed : {0x10000, 0x10001}) {
        Minefield field;
        const ObjectId id = field.lay(at(10, 10));
        field.mine(id).entity.block.halve_impulse = 1;
        field.mine(id).entity.block.speed_y = Fixed::from_raw(speed);
        field.frame(id);
        const auto queued = field.events.told<SoundQueued>();
        CHECK(queued.size() == (speed > 0x10000 ? 1U : 0U));
    }
}
