// SPDX-License-Identifier: GPL-3.0-or-later
// Crates: the constructor's placement and parachute, the frame's fall,
// sinking and going off, the messages that set one off, and the hidden
// weapon drawn when it is seen.
#include <objects/crate.hh>
#include <world/entities.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/effects_thrown.hh>
#include <wh/sim/messages/blast_message.hh>
#include <wh/sim/messages/payload.hh>
#include <wh/sim/messages/push.hh>

#include <support/match_checks.hh>
#include <support/test_world.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <optional>
#include <ranges>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

using namespace wh::sim;
using testing::TestWorld;
using wh::math::Fixed;
using wh::sim::testing::noted;

namespace {

// Teams 1 and 2 on the 64 pixel square test map, with the launcher the
// crates go under (registry keys (0, 25)), entity handle 9 free, and the
// crate shapes one pixel.
struct Yard : TestWorld {
    Yard() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        launcher = state.objects.add(root, listener);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slot_count = 1;
        state.setup.shapes[5] = testing::solid_shape(1, 1);
        state.setup.shapes[2] = testing::solid_shape(1, 1);
        state.settings.logic_version = 500;
    }

    ObjectId launcher = NO_OBJECT;

    ObjectId spawn(const CrateContents& contents, CrateEntry entry = CrateEntry::DROPPED) {
        ObjectId id = NO_OBJECT;
        with_delivery([&](MatchDelivery& delivery) { id = spawn_crate(delivery, contents, entry); });
        return id;
    }

    ObjectId spawn_at(std::int32_t x, std::int32_t y, CrateKind kind = CrateKind::WEAPON,
                      CrateEntry entry = CrateEntry::DROPPED) {
        CrateContents contents{};
        contents.drop_x = Fixed::from_int(x);
        contents.drop_y = Fixed::from_int(y);
        contents.kind = kind;
        contents.weapon = Weapon::BAZOOKA;
        return spawn(contents, entry);
    }

    Crate& crate(ObjectId id) { return state.objects.get<Crate>(id); }

    CrateState crate_state(ObjectId id) { return static_cast<CrateState>(crate(id).entity.block.state); }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }

    void frame(ObjectId id) { deliver(id, Message{.id = MessageId::FRAME}); }

    void send(ObjectId id, MessageId message_id, const Payload& payload) {
        deliver(id, Message{.id = message_id, .payload = payload, .size = PAYLOAD_SIZE});
    }
};

}  // namespace

TEST_CASE("a dropped crate joins the launcher and the crates' list, its parachute closed", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10);
    REQUIRE(id != NO_OBJECT);
    CHECK(yard.state.objects.at(id).owner == yard.launcher);
    CHECK(yard.state.world.layers[std::to_underlying(Layer::CRATES)].size() == 1);
    CHECK(yard.state.transient.crate_count == 1);
    const Crate& crate = yard.crate(id);
    CHECK(crate.block.handle_slot == 9);
    const EntityBlock& entity = crate.entity.block;
    CHECK(entity.shape == 5u);
    CHECK(entity.x == Fixed::from_int(20));
    CHECK(entity.y == Fixed::from_int(10));
    CHECK(entity.collides_with == 0x40080Eu);
    CHECK(entity.bounce_x == Fixed{});
    CHECK(entity.bounce_y == Fixed::from_raw(0x8000));
    CHECK(entity.wind_scale == Fixed{});
    CHECK(entity.mass == Fixed::from_int(1));
    CHECK(entity.targetable == 1u);
    CHECK(yard.crate_state(id) == CrateState::DROPPING);
    CHECK(entity.speed_scale == Fixed{});
    CHECK(yard.state.unported.parts.empty());
}

TEST_CASE("the control rules add the swinging and the floating worms to what a crate hits", "[crate]") {
    for (const auto& [rules, layers] : {std::pair{1, 0x40080Eu}, std::pair{2, 0x40082Eu}, std::pair{8, 0x40083Eu}}) {
        Yard yard;
        yard.state.setup.control_rules = static_cast<std::uint8_t>(rules);
        const ObjectId id = yard.spawn_at(20, 10);
        CHECK(yard.crate(id).entity.block.collides_with == layers);
    }
}

TEST_CASE("a crate high above the map comes on its open parachute", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, -200, CrateKind::WEAPON, CrateEntry::PARACHUTE);
    CHECK(yard.crate_state(id) == CrateState::PARACHUTE);
    CHECK(yard.crate(id).entity.block.speed_scale == Fixed::from_raw(0xE8F5));
    // A timed crate's parachute brakes by its fall speed, its fuse in ms.
    CrateContents timed{};
    timed.kind = CrateKind::TIMED;
    timed.fall_speed = 250;
    timed.fuse_seconds = 3;
    const ObjectId other = yard.spawn(timed, CrateEntry::PARACHUTE);
    CHECK(yard.crate(other).entity.block.speed_scale == Fixed::from_raw((250 << 16) / 500 + 0xCCCC));
    CHECK(yard.crate(other).block.fuse_ms == 3000);
}

TEST_CASE("a crate whose drop point is in the landscape starts 16 pixels at a time higher", "[crate]") {
    Yard yard;
    yard.solid(20, 0, 21, 11);
    const ObjectId id = yard.spawn_at(20, 10);
    CHECK(yard.crate(id).entity.block.y == Fixed::from_int(-6));
    // A worm there is no matter.
    Yard worms;
    worms.place_worm(1, 1, 20, 10);
    worms.state.world.layers[std::to_underlying(Layer::STANDING_WORMS)].append(worms.worm_id(1, 1));
    CHECK(worms.crate(worms.spawn_at(20, 10)).entity.block.y == Fixed::from_int(10));
}

TEST_CASE("a weapon crate of a utility is a utility crate, unless its weapon is hidden", "[crate]") {
    for (const auto& [weapon, hidden, kind] :
         {std::tuple{Weapon::FASTWALK, CrateReveal::KNOWN, CrateKind::UTILITY},
          std::tuple{Weapon::JET_PACK, CrateReveal::KNOWN, CrateKind::UTILITY},
          std::tuple{Weapon::CRATE_SHOWER, CrateReveal::KNOWN, CrateKind::UTILITY},
          std::tuple{Weapon::MAGIC_BULLET, CrateReveal::KNOWN, CrateKind::WEAPON},
          // Past the table.
          std::tuple{static_cast<Weapon>(71), CrateReveal::KNOWN, CrateKind::WEAPON},
          std::tuple{Weapon::FASTWALK, CrateReveal::FROM_CHOICES, CrateKind::WEAPON}}) {
        Yard yard;
        CrateContents contents{};
        contents.kind = CrateKind::WEAPON;
        contents.weapon = weapon;
        contents.hidden = hidden;
        CHECK(yard.crate(yard.spawn(contents)).block.contents.kind == kind);
    }

    Yard yard;
    CrateContents utility{};
    utility.kind = CrateKind::UTILITY;
    utility.weapon = Weapon::FASTWALK;
    CHECK(yard.crate(yard.spawn(utility)).block.contents.kind == CrateKind::UTILITY);
    CrateContents health{};
    health.kind = CrateKind::HEALTH;
    health.weapon = Weapon::FASTWALK;
    CHECK(yard.crate(yard.spawn(health)).block.contents.kind == CrateKind::HEALTH);
}

TEST_CASE("a team's weapons crate is thrown up from layer 12 without a parachute", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPONS);
    const EntityBlock& entity = yard.crate(id).entity.block;
    CHECK(entity.shape == 2u);
    CHECK(yard.crate_state(id) == CrateState::FALLING);
    CHECK(entity.speed_scale == Fixed::from_int(1));
    CHECK(entity.speed_y == Fixed::from_int(-4));
    CHECK(entity.layer == Layer::UNKNOWN_12);
}

TEST_CASE("a crate placed on the ground, one a mission counts, or one without a launcher is reported", "[crate]") {
    Yard placed;
    placed.spawn_at(20, 10, CrateKind::WEAPON, CrateEntry::PLACED);
    CHECK(noted(placed.state, "a crate placed on the ground"));
    Yard counted;
    CrateContents contents{};
    contents.counted = 1;
    const ObjectId id = counted.spawn(contents);
    CHECK(noted(counted.state, "a crate a mission counts, as it is made"));
    counted.with_delivery([&](MatchDelivery& delivery) { remove_crate(delivery, id); });
    CHECK(noted(counted.state, "a crate a mission counts, as it goes"));
    Yard bare;
    bare.state.objects.remove(bare.launcher);
    CHECK(bare.spawn_at(20, 10) == NO_OBJECT);
    CHECK(noted(bare.state, "a crate without its launcher"));
}

TEST_CASE("a dropped crate opens its parachute after a while, unless it is near the ground", "[crate]") {
    for (const auto& [ground, state] : {std::pair{40, CrateState::PARACHUTE}, std::pair{20, CrateState::FALLING}}) {
        Yard yard;
        yard.state.landscape.mask = testing::empty_mask(64, 400);
        yard.solid(0, 10 + 180 + ground - 40, 64, 400);
        const ObjectId id = yard.spawn_at(20, 10);

        for (int frame = 0; frame < 50; ++frame) {
            yard.frame(id);
        }

        CHECK(yard.crate_state(id) == CrateState::DROPPING);
        CHECK(yard.crate(id).block.parachute_wait == 50 * 1310);
        yard.frame(id);
        CHECK(yard.crate_state(id) == state);
    }
}

TEST_CASE("a crate lets go of its parachute 100 pixels above the ground", "[crate]") {
    for (const auto& [ground, state] : {std::pair{120, CrateState::PARACHUTE}, std::pair{96, CrateState::FALLING}}) {
        Yard yard;
        yard.state.landscape.mask = testing::empty_mask(64, 400);
        yard.solid(0, ground, 64, 400);
        const ObjectId id = yard.spawn_at(20, 0, CrateKind::WEAPON, CrateEntry::PARACHUTE);
        yard.frame(id);
        CHECK(yard.crate_state(id) == state);
    }
}

TEST_CASE("a moving crate keeps its handle fresh and the physics running", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPON, CrateEntry::PARACHUTE);
    yard.crate(id).entity.block.speed_y = Fixed::from_int(1);
    yard.state.data.frame.physics_countdown = 0;
    yard.frame(id);
    CHECK(yard.state.data.frame.physics_countdown == 12);
}

TEST_CASE("a drowned crate sinks and bubbles", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPON, CrateEntry::PARACHUTE);
    yard.crate(id).entity.block.drowned = 1;
    yard.state.data.frame.water_level = 7;
    const std::uint32_t before = yard.state.data.random.secondary_random;

    for (int frame = 0; frame < 4; ++frame) {
        yard.frame(id);
    }

    CHECK(yard.crate_state(id) == CrateState::SINKING);
    CHECK(yard.crate(id).entity.block.speed_scale == Fixed::from_int(1));
    // One bubble in four frames.
    wh::math::Lcg random(before);
    random.next();
    CHECK(yard.state.data.random.secondary_random == random.state());
    const EntityBlock& entity = yard.crate(id).entity.block;
    CHECK(yard.events.told<BubbleReleased>() == std::vector{BubbleReleased{.x = entity.x,
                                                                           .y = entity.y,
                                                                           .sizing = BubbleSizing::LOW_QUARTER,
                                                                           .water_line = 7,
                                                                           .secondary_random = before}});
}

TEST_CASE("a crate below the map's bottom goes; a mission's may end the match", "[crate]") {
    for (const std::int32_t ends : {0, 1}) {
        Yard yard;
        yard.state.data.frame.lowest_spawn_y = 30;
        CrateContents contents{};
        contents.kind = CrateKind::WEAPON;
        contents.drop_y = Fixed::from_int(30);
        contents.ends_match = ends;
        const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
        yard.frame(id);
        CHECK(yard.gone(id));
        CHECK(yard.state.transient.crate_count == 0);
        CHECK(yard.state.data.handles.free_slot_count == 1);
        CHECK(yard.state.data.random.game_state == (ends != 0 ? GameState::OVER : GameState::PLAYING));
    }
}

TEST_CASE("a crate set off explodes, throws fire and goes", "[crate]") {
    Yard yard;
    CrateContents contents{};
    contents.kind = CrateKind::HEALTH;
    contents.drop_x = Fixed::from_int(20);
    contents.drop_y = Fixed::from_int(10);
    contents.ends_match = 1;
    const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
    EventListener listener{};
    listener.keys = {.first = 0, .second = static_cast<std::uint8_t>(RegistryKind::FIRES)};
    const ObjectId fires = yard.state.objects.add(yard.root, listener);
    yard.state.settings.max_fires = 4;
    yard.send(id, MessageId::PUSH, encode(Push{.team = 2}));
    CHECK(yard.crate_state(id) == CrateState::BLOWING_UP);
    CHECK(yard.crate(id).block.blown_up_by == 2);
    yard.frame(id);
    CHECK(yard.gone(id));
    CHECK(yard.state.data.random.game_state == GameState::OVER);
    // Four fires of 3000 ms and 5 generations, the team's that set it off.
    const auto lit = yard.state.objects.at(fires).children.slots();
    REQUIRE(lit.size() == 4);

    for (const ObjectId fire : lit) {
        const FireLaunch& launch = yard.state.objects.get<Fire>(fire).block.launch;
        CHECK(launch.lifetime_ms == 3000);
        CHECK(launch.generations == 5);
        CHECK(launch.team == 2);
    }
}

namespace {

// The projectiles under the launcher.
std::vector<const Projectile*> sheep_of(const Yard& yard) {
    std::vector<const Projectile*> found;

    for (const ObjectId child : yard.state.objects.at(yard.launcher).children.slots()) {
        if (const auto* const node = yard.state.objects.find(child)) {
            if (const auto* const projectile = std::get_if<Projectile>(&node->kind)) {
                found.push_back(projectile);
            }
        }
    }

    return found;
}

// A crate of `kind` holding `weapon` set off and gone, its bag pair 1 holding
// the tokens 0 and 1.
struct Blown {
    Yard yard;

    explicit Blown(std::int32_t logic = 500, bool option = false) {
        yard.state.settings.logic_version = logic;

        if (option) {
            yard.state.data.random.excluded_drop_kind_shift = 1;
            yard.state.settings.weapon_options = 1;
        }

        ShuffleBag& bag = yard.state.data.random.bags[2];
        bag.entries[0] = 0;
        bag.entries[1] = 1;
        bag.remaining = 2;
        yard.state.setup.map_width = 640;
        yard.state.setup.map_height = 480;
    }

    void go_off(CrateKind kind, Weapon weapon) {
        CrateContents contents{};
        contents.kind = kind;
        contents.weapon = weapon;

        if (kind == CrateKind::WEAPONS) {
            contents.weapons.at(static_cast<std::size_t>(weapon)) = 1;
        }

        const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
        yard.send(id, MessageId::BLOW_UP_CRATE, {});
        yard.frame(id);
    }
};

}  // namespace

TEST_CASE("a crate's Sheep, or any weapon under the scheme's option, jumps out of it as it goes off", "[crate]") {
    struct Case {
        CrateKind kind;
        Weapon weapon;
        bool option;
        bool loose;
    };

    for (const Case& test :
         {Case{CrateKind::WEAPON, Weapon::SHEEP, false, true},
          Case{CrateKind::WEAPONS, Weapon::SUPER_SHEEP, false, true},
          Case{CrateKind::WEAPONS, Weapon::BAZOOKA, false, false}, Case{CrateKind::WEAPON, Weapon::BAZOOKA, true, true},
          Case{CrateKind::WEAPON, Weapon::BAZOOKA, false, false},
          Case{CrateKind::UTILITY, Weapon::SHEEP, false, false}}) {
        CAPTURE(test.kind, test.weapon, test.option);
        Blown blown(500, test.option);
        blown.go_off(test.kind, test.weapon);
        CHECK(sheep_of(blown.yard).size() == (test.loose ? 1U : 0U));
    }
}

TEST_CASE("a crate's weapon cries at the crate as it goes off: the sheep let loose bleats", "[crate]") {
    using wh::ids::EffectSample;

    struct Case {
        CrateKind kind{};
        Weapon weapon{};
        std::optional<EffectSample> cry;
    };

    for (const Case& test : {Case{CrateKind::WEAPON, Weapon::HOMING_PIGEON, EffectSample::PIGEON_COO},
                             Case{CrateKind::WEAPON, Weapon::HOLY_GRENADE, EffectSample::HOLY_GRENADE},
                             Case{CrateKind::WEAPON, Weapon::SALLY_ARMY, EffectSample::SALVATION_ARMY},
                             Case{CrateKind::WEAPON, Weapon::MAD_COW, EffectSample::COW_MOO},
                             Case{CrateKind::WEAPON, Weapon::OLD_WOMAN, EffectSample::OLD_WOMAN},
                             Case{CrateKind::WEAPONS, Weapon::DONKEY, EffectSample::HOLY_DONKEY},
                             Case{CrateKind::WEAPON, Weapon::SHEEP, EffectSample::SHEEP_BAA},
                             Case{CrateKind::WEAPON, Weapon::BAZOOKA, std::nullopt}}) {
        CAPTURE(test.kind, test.weapon);
        Blown blown;
        CrateContents contents{};
        contents.kind = test.kind;
        contents.weapon = test.weapon;

        if (test.kind == CrateKind::WEAPONS) {
            contents.weapons.at(static_cast<std::size_t>(contents.weapon)) = 1;
        }

        const ObjectId id = blown.yard.spawn(contents, CrateEntry::PARACHUTE);
        const Fixed x = blown.yard.crate(id).entity.block.x;
        blown.yard.events.events.clear();
        blown.yard.send(id, MessageId::BLOW_UP_CRATE, {});
        blown.yard.frame(id);
        // After the fires' whoosh, at the crate, priority 2.
        const auto queued = blown.yard.events.told<SoundQueued>();
        const auto whoosh = std::ranges::find_if(
            queued, [](const SoundQueued& sound) { return sound.sound == wh::ids::Sound{EffectSample::PETROL}; });
        REQUIRE(whoosh != queued.end());
        const auto after = std::ranges::subrange(std::next(whoosh), queued.end());
        REQUIRE(after.size() == (test.cry ? 1U : 0U));

        if (test.cry) {
            const SoundQueued& cry = after.front();
            CHECK(cry.sound == wh::ids::Sound{test.cry.value()});
            CHECK(cry.priority == 2);
            CHECK(cry.pitch.raw() == 0x10000);
            CHECK(cry.volume.raw() == 0x10000);
            CHECK(cry.source.object == id);
            CHECK(cry.source.x == x);
        }
    }
}

TEST_CASE("a sheep kept in its crate by the weight in flight does not bleat", "[crate]") {
    Blown blown;
    blown.yard.state.transient.weapon_load = 694;
    blown.go_off(CrateKind::WEAPON, Weapon::SHEEP);
    const auto queued = blown.yard.events.told<SoundQueued>();
    CHECK(std::ranges::none_of(queued, [](const SoundQueued& sound) {
        return sound.sound == wh::ids::Sound{wh::ids::EffectSample::SHEEP_BAA};
    }));
}

TEST_CASE("a crate's sheep jumps up 8 pixels a frame and 1.5 to the side the bag picks", "[crate]") {
    // Each side: a bag of one token.
    for (const std::uint32_t token : {0U, 1U}) {
        Blown one_way;
        ShuffleBag& bag = one_way.yard.state.data.random.bags[2];
        bag.entries[0] = token;
        bag.entries[1] = token;
        one_way.go_off(CrateKind::WEAPON, Weapon::SHEEP);
        const auto jumped = sheep_of(one_way.yard);
        REQUIRE(jumped.size() == 1);
        CHECK(jumped[0]->block.launch.speed_x.raw() == (token != 0 ? -0x18000 : 0x18000));
    }

    Blown blown;
    blown.go_off(CrateKind::WEAPON, Weapon::SHEEP);
    const auto sheep = sheep_of(blown.yard);
    REQUIRE(sheep.size() == 1);
    const LaunchParams& launch = sheep[0]->block.launch;
    // The token drawn from the bag picks the side.
    const ShuffleBag& drawn = blown.yard.state.data.random.bags[3];
    REQUIRE(drawn.remaining == 1);
    CHECK(launch.speed_x.raw() == (drawn.entries[0] != 0 ? -0x18000 : 0x18000));
    CHECK(launch.speed_y.raw() == -0x80000);
    CHECK(launch.target_x == Fixed::from_int(320));
    CHECK(launch.target_y == Fixed::from_int(240));
    CHECK(launch.team == 0);
    CHECK(blown.yard.state.data.random.bags[2].remaining == 1);
}

TEST_CASE("no sheep jumps out while the weapons in flight weigh too much; before logic version 60 that ends the game",
          "[crate]") {
    for (const std::int32_t logic : {60, 59}) {
        CAPTURE(logic);
        Blown blown(logic);
        blown.yard.state.transient.weapon_load = 694;
        blown.go_off(CrateKind::WEAPON, Weapon::SHEEP);
        CHECK(sheep_of(blown.yard).empty());
        CHECK(blown.yard.state.data.random.bags[2].remaining == 2);
        CHECK((blown.yard.state.data.random.game_state == GameState::FAULT) == (logic < 60));
    }
}

TEST_CASE("a crate's sheep without the launcher is reported", "[crate]") {
    Blown blown;
    CrateContents contents{};
    contents.kind = CrateKind::WEAPON;
    contents.weapon = Weapon::SHEEP;
    const ObjectId id = blown.yard.spawn(contents, CrateEntry::PARACHUTE);
    std::get<EventListener>(blown.yard.state.objects.at(blown.yard.launcher).kind).keys = {};
    blown.yard.send(id, MessageId::BLOW_UP_CRATE, {});
    blown.yard.frame(id);
    CHECK(noted(blown.yard.state, "a crate's sheep without its launcher"));
}

TEST_CASE("a timed crate going off or counting down is reported", "[crate]") {
    Yard yard;
    CrateContents contents{};
    contents.kind = CrateKind::TIMED;
    contents.fuse_seconds = 1;
    contents.ends_match = 1;
    const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
    yard.frame(id);
    CHECK(noted(yard.state, "a timed crate's fuse"));
    yard.crate(id).block.fuse_ms = 0;
    yard.send(id, MessageId::BLOW_UP_CRATE, {});
    yard.frame(id);
    CHECK(noted(yard.state, "a timed crate going off"));
    // Only its fuse's end would end the match.
    CHECK(yard.state.data.random.game_state == GameState::PLAYING);
    CHECK(yard.gone(id));
}

TEST_CASE("the walkers a crate lets loose", "[crate]") {
    CHECK(drop_weight_kind(Weapon::SHEEP, Rules{400}));
    CHECK(drop_weight_kind(Weapon::AQUA_SHEEP, Rules{400}));
    CHECK(drop_weight_kind(Weapon::SHEEP_STRIKE, Rules{400}));
    CHECK_FALSE(drop_weight_kind(Weapon::SHEEP_LAUNCHER, Rules{489}));
    CHECK(drop_weight_kind(Weapon::SHEEP_LAUNCHER, Rules{490}));
    CHECK_FALSE(drop_weight_kind(Weapon::BAZOOKA, Rules{500}));
}

TEST_CASE("an explosion that reaches a crate sets it off for its team", "[crate]") {
    for (const auto& [reach, logic] : {std::pair{20, 500}, std::pair{20, 77}, std::pair{1, 500}}) {
        Yard yard;
        yard.state.settings.logic_version = logic;
        const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPON, CrateEntry::PARACHUTE);
        const Explosion blast{.kind = BlastKind::PLAIN,
                              .x = Fixed::from_int(30),
                              .y = Fixed::from_int(10),
                              .push_percent = 100,
                              .strength = reach,
                              .reports = 1,
                              .team = 2};
        Payload words = encode(blast);
        yard.deliver(id, Message{.id = MessageId::EXPLOSION, .payload = words, .size = PAYLOAD_SIZE, .shared = words});
        const bool hit = reach > 1;
        CHECK((yard.crate_state(id) == CrateState::BLOWING_UP) == hit);
        CHECK(yard.crate(id).block.blown_up_by == (hit ? 2 : 0));
        CHECK(yard.crate(id).entity.block.impulse_total == 0);
        // It never reports; before logic version 78 it clears the sender's
        // word 5 too, for the objects after it.
        CHECK(words[5] == (logic < 78 ? 0 : 1));
    }

    Yard quiet;
    const ObjectId id = quiet.spawn_at(20, 10, CrateKind::WEAPON, CrateEntry::PARACHUTE);
    quiet.send(id, MessageId::EXPLOSION,
               encode(Explosion{.x = Fixed::from_int(30), .y = Fixed::from_int(10), .strength = 20}));
    CHECK(quiet.crate_state(id) == CrateState::BLOWING_UP);
}

TEST_CASE("message ANNOUNCE lets go of the parachute", "[crate]") {
    for (const auto& [entry, state] :
         {std::pair{CrateEntry::DROPPED, CrateState::FALLING}, std::pair{CrateEntry::PARACHUTE, CrateState::FALLING}}) {
        Yard yard;
        const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPON, entry);
        yard.send(id, MessageId::ANNOUNCE, {});
        CHECK(yard.crate_state(id) == state);
        CHECK(yard.crate(id).entity.block.bounce_y == Fixed::from_raw(0x3333));
    }

    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPONS);
    yard.send(id, MessageId::ANNOUNCE, {});
    CHECK(yard.crate(id).entity.block.bounce_y == Fixed::from_raw(0x8000));
}

TEST_CASE("drawing passes a crate by; other messages go to the entity", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10);
    const Crate before = yard.crate(id);
    yard.send(id, MessageId::RENDER, {});
    yard.send(id, MessageId::PRESENTATION, {});
    yard.send(id, MessageId::WAIT, {});
    CHECK(yard.crate(id).block.parachute_wait == before.block.parachute_wait);
}

TEST_CASE("every message marks a crate dropped among several", "[crate]") {
    for (const auto& [drops, mode, marked] : {std::tuple{0, 0, 0u}, std::tuple{2, 0, 1u}, std::tuple{2, 4, 0u}}) {
        Yard yard;
        yard.state.settings.drops_after_shot = static_cast<std::uint8_t>(drops);
        yard.state.settings.emulation_bucket = static_cast<std::int8_t>(mode);
        const ObjectId id = yard.spawn_at(20, 10);
        yard.send(id, MessageId::RENDER, {});
        CHECK(yard.crate(id).block.contents.several_dropped == marked);
    }
}

TEST_CASE("a crate spy sees a hidden weapon drawn", "[crate]") {
    for (const std::uint32_t flags : {0x20u, 0u}) {
        Yard yard;
        yard.state.setup.weapons.at(5).crate_payload = 3;
        CrateContents contents{};
        contents.kind = CrateKind::WEAPON;
        contents.hidden = CrateReveal::FROM_CHOICES;
        contents.choice_count = 1;
        contents.choices.at(0) = {.weapon = Weapon::SHEEP_LAUNCHER, .weight = 10};
        const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
        yard.state.data.teams.teams[1].flags = flags;
        yard.frame(id);
        CHECK(yard.crate(id).block.contents.weapon == (flags != 0 ? Weapon::SHEEP_LAUNCHER : Weapon::NONE));
        CHECK(yard.crate(id).block.contents.amount == (flags != 0 ? 3 : 0));
        CHECK(yard.crate(id).block.contents.hidden == (flags != 0 ? CrateReveal::KNOWN : CrateReveal::FROM_CHOICES));
    }
}

TEST_CASE("a hidden weapon from the bag is drawn until it is of the crate's kind", "[crate]") {
    for (const auto& [kind, expected] :
         {std::pair{CrateKind::WEAPON, Weapon::CLUSTER_BOMB}, std::pair{CrateKind::UTILITY, Weapon::FASTWALK}}) {
        Yard yard;
        ShuffleBag& bag = yard.state.data.random.bags[4];
        bag.entries[0] = 64;
        bag.entries[1] = 7;
        bag.remaining = 2;
        Crate crate{};
        crate.block.contents.kind = kind;
        crate.block.contents.hidden = CrateReveal::FROM_BAG;
        reveal_contents(crate, yard.state);
        CHECK(crate.block.contents.weapon == expected);
        CHECK(crate.block.contents.hidden == CrateReveal::KNOWN);
    }

    // Nothing hidden: nothing drawn.
    Yard yard;
    Crate crate{};
    crate.block.contents.weapon = Weapon::MORTAR;
    const std::uint32_t before = yard.state.data.random.match_random;
    reveal_contents(crate, yard.state);
    CHECK(crate.block.contents.weapon == Weapon::MORTAR);
    CHECK(yard.state.data.random.match_random == before);
}

TEST_CASE("a hidden weapon list that draws nothing leaves no weapon", "[crate]") {
    Yard yard;
    Crate crate{};
    crate.block.contents.kind = CrateKind::WEAPON;
    crate.block.contents.hidden = CrateReveal::FROM_CHOICES;
    reveal_contents(crate, yard.state);
    CHECK(crate.block.contents.weapon == Weapon::NONE);
}

TEST_CASE("a crate takes no hit from what runs into it", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10);
    std::int32_t result = -1;
    yard.with_delivery(
        [&](MatchDelivery& delivery) { result = respond_to_hit(delivery, id, yard.landscape, HitSide::UP); });
    CHECK(result == 0);
}

TEST_CASE("the utilities go in utility crates, the other weapons in weapon crates", "[crate]") {
    CHECK(crate_kind_of(Weapon::MAGIC_BULLET) == CrateKind::WEAPON);
    CHECK(crate_kind_of(Weapon::JET_PACK) == CrateKind::UTILITY);
    CHECK(crate_kind_of(Weapon::CRATE_SHOWER) == CrateKind::UTILITY);
    CHECK(crate_kind_of(static_cast<Weapon>(71)) == CrateKind::WEAPON);  // past the table
}

TEST_CASE("the scheme's option bit 1 alone lets nothing loose without the copied byte", "[crate]") {
    Yard yard;
    yard.state.data.random.excluded_drop_kind_shift = 1;
    CrateContents contents{};
    contents.kind = CrateKind::WEAPON;
    contents.weapon = Weapon::BAZOOKA;
    const ObjectId id = yard.spawn(contents, CrateEntry::PARACHUTE);
    yard.send(id, MessageId::BLOW_UP_CRATE, {});
    yard.frame(id);
    // The crate goes off and no sheep comes out, nor is one tried for.
    CHECK(yard.gone(id));
    CHECK(sheep_of(yard).empty());
    CHECK_FALSE(noted(yard.state, "a crate's sheep without its launcher"));
}

TEST_CASE("a falling crate only falls", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::WEAPONS);
    yard.frame(id);
    CHECK(yard.crate_state(id) == CrateState::FALLING);
}

TEST_CASE("a crate's arrival sounds at it: dropped, on its parachute, or a team's weapons crate", "[crate]") {
    using wh::ids::EffectSample;
    const std::vector<std::tuple<CrateKind, CrateEntry, EffectSample, std::int32_t>> cases{
        {CrateKind::WEAPON, CrateEntry::DROPPED, EffectSample::TELEPORT, 2},
        {CrateKind::WEAPON, CrateEntry::PARACHUTE, EffectSample::AIR_STRIKE, 2},
        {CrateKind::WEAPONS, CrateEntry::DROPPED, EffectSample::DONOR_CARD_APPEARS, 8}};

    for (const auto& [kind, entry, sound, priority] : cases) {
        Yard yard;
        const ObjectId id = yard.spawn_at(20, 10, kind, entry);
        const auto queued = yard.events.told<SoundQueued>();
        REQUIRE(queued.size() == 1);
        CHECK(queued[0].sound == wh::ids::Sound{sound});
        CHECK(queued[0].priority == priority);
        CHECK(queued[0].source.object == id);
        CHECK(queued[0].source.x == yard.crate(id).entity.block.x);
    }
}

TEST_CASE("a crate that goes off whooshes as its fires fly", "[crate]") {
    Yard yard;
    const ObjectId id = yard.spawn_at(20, 10, CrateKind::HEALTH, CrateEntry::PARACHUTE);
    yard.events.events.clear();
    yard.send(id, MessageId::PUSH, encode(Push{.team = 2}));
    yard.frame(id);
    const auto queued = yard.events.told<SoundQueued>();
    REQUIRE_FALSE(queued.empty());
    CHECK(queued.back().sound == wh::ids::Sound{wh::ids::EffectSample::PETROL});
    CHECK(queued.back().priority == 2);
}

TEST_CASE("a crate knocks a fifth as loud as its speed, unless an earthquake shakes the map", "[crate]") {
    for (const std::int32_t shake : {0, 8}) {
        Yard yard;
        yard.state.data.random.quake_shake = shake;
        const ObjectId id = yard.spawn_at(20, 10);
        yard.crate(id).entity.block.speed_y = Fixed::from_raw(0x50000);
        yard.with_delivery([&](MatchDelivery& delivery) { confirm_hit(delivery, id, yard.landscape, HitSide::DOWN); });
        const auto started = yard.events.told<SoundStarted>();
        REQUIRE(started.size() == (shake == 0 ? 1U : 0U));

        if (shake == 0) {
            CHECK(started[0].sound == wh::ids::Sound{wh::ids::EffectSample::CRATE_IMPACT});
            CHECK(started[0].volume.raw() == 0x10000);
        }
    }
}
