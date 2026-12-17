// SPDX-License-Identifier: GPL-3.0-or-later
// A worm taking crates: what each kind gives, the utilities the scheme uses
// at once, the crates passed over, and the repeat from logic version 434.
#include <objects/crate.hh>
#include <worms/worm_physics.hh>
#include <worms/worm_pickup.hh>

#include <wh/sim/events/line_queued.hh>
#include <wh/sim/messages/status_line.hh>
#include <wh/sim/state/realtime.hh>

#include <support/match_checks.hh>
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
using wh::sim::testing::noted;

namespace {

// Worm (1, 1) at (20, 20) may pick crates up; team 2 is another alliance.
struct Pickup : TestWorld {
    Pickup() : TestWorld({1, 1}) {
        EventListener listener{};
        listener.keys = {.first = 0, .second = 25};
        launcher = state.objects.add(root, listener);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slots[1] = 10;
        state.data.handles.free_slot_count = 2;
        state.setup.shapes[5] = testing::solid_shape(1, 1);
        state.setup.shapes[2] = testing::solid_shape(1, 1);
        state.settings.logic_version = 500;
        set_alliance(2, 1);
        place_worm(1, 1, 20, 20);
        worm(1, 1).block.pickup_scan_pending = 1;
        record(1, 1).health = 50;
    }

    ObjectId launcher = NO_OBJECT;

    ObjectId drop(CrateContents contents, std::int32_t x = 20, std::int32_t y = 20) {
        contents.drop_x = Fixed::from_int(x);
        contents.drop_y = Fixed::from_int(y);
        ObjectId id = NO_OBJECT;
        with_delivery([&](MatchDelivery& delivery) { id = spawn_crate(delivery, contents, CrateEntry::PARACHUTE); });
        return id;
    }

    CrateKind take(bool* double_time = nullptr) {
        CrateKind taken = CrateKind::NONE;
        call(worm_id(1, 1),
             [&](auto&, MatchDelivery& delivery) { taken = collect_crate(worm(1, 1), delivery, double_time); });
        return taken;
    }

    std::int32_t take_all() {
        std::int32_t taken = 0;
        call(worm_id(1, 1), [&](auto&, MatchDelivery& delivery) { taken = collect_crates(worm(1, 1), delivery); });
        return taken;
    }

    std::int32_t& count(std::uint32_t alliance, Weapon weapon) {
        return state.data.teams.inventories.at(alliance).counts.at(weapon_index(weapon));
    }

    bool gone(ObjectId id) { return state.objects.at(id).removed; }
};

CrateContents weapon_crate(Weapon weapon, std::int32_t amount) {
    CrateContents contents{};
    contents.kind = CrateKind::WEAPON;
    contents.weapon = weapon;
    contents.amount = amount;
    return contents;
}

}  // namespace

TEST_CASE("a worm takes a weapon crate's weapons for its alliance", "[worm pickup]") {
    for (const auto& [before, amount, after] : {std::tuple{2, 3, 5}, std::tuple{-1, 3, -1}, std::tuple{2, -1, -1}}) {
        Pickup pickup;
        pickup.count(0, Weapon::BAZOOKA) = before;
        const ObjectId id = pickup.drop(weapon_crate(Weapon::BAZOOKA, amount));
        CHECK(pickup.take() == CrateKind::WEAPON);
        CHECK(pickup.count(0, Weapon::BAZOOKA) == after);
        CHECK(pickup.gone(id));
        CHECK(pickup.state.transient.crate_count == 0);
        CHECK(pickup.record(1, 1).pickups_kind_1 == 1);
    }
}

TEST_CASE("a worm takes a utility crate as a weapon crate", "[worm pickup]") {
    Pickup pickup;
    pickup.drop(weapon_crate(Weapon::LOWGRAVITY, 1));
    CHECK(pickup.take() == CrateKind::WEAPON);
    CHECK(pickup.count(0, Weapon::LOWGRAVITY) == 1);
}

TEST_CASE("the Double Time taken is told to the caller", "[worm pickup]") {
    Pickup pickup;
    pickup.drop(weapon_crate(Weapon::DOUBLE_TIME, 1));
    bool double_time = false;
    pickup.take(&double_time);
    CHECK(double_time);
    Pickup other;
    other.drop(weapon_crate(Weapon::BAZOOKA, 1));
    bool none = false;
    other.take(&none);
    CHECK_FALSE(none);
}

TEST_CASE("under the scheme's instant utilities some utilities act at once", "[worm pickup]") {
    // The weapon, whether the team has a worm in play, whether one waits to
    // be placed, the logic version, its delay flag: whether it acted at once.
    for (const auto& [weapon, active, waiting, logic, flag, at_once] :
         {std::tuple{Weapon::DAMAGEX2, 0u, false, 500, 0, true},
          std::tuple{Weapon::CRATE_SHOWER, 0u, false, 500, 1, true},
          std::tuple{Weapon::CRATESPY, 1u, true, 500, 0, true}, std::tuple{Weapon::CRATESPY, 1u, false, 500, 0, false},
          std::tuple{Weapon::CRATESPY, 1u, true, 483, 0, false},
          std::tuple{Weapon::INVISIBILITY, 0u, false, 500, 0, false},
          std::tuple{Weapon::BAZOOKA, 0u, false, 500, 0, false}}) {
        Pickup pickup;
        pickup.state.settings.instant_utilities = true;
        pickup.state.settings.logic_version = logic;
        pickup.state.data.teams.teams[0].active_worm = active;

        if (waiting) {
            pickup.record(2, 1).control_state = WormState::AWAITING_SPAWN;
        }

        pickup.state.data.teams.inventories[0].flags.at(weapon_index(weapon)) = flag;
        pickup.drop(weapon_crate(weapon, 1));
        pickup.take();
        CHECK(pickup.count(0, weapon) == (at_once ? 0 : 1));
    }

    Pickup plain;
    plain.drop(weapon_crate(Weapon::DAMAGEX2, 1));
    plain.take();
    CHECK(plain.count(0, Weapon::DAMAGEX2) == 1);
}

TEST_CASE("a health crate heals the worm unless more damage than health waits", "[worm pickup]") {
    for (const auto& [pending, logic, health] : {std::tuple{0u, 500, 75}, std::tuple{60u, 500, 50},
                                                 std::tuple{60u, 30, 75}, std::tuple{0x80000000u, 500, 75}}) {
        Pickup pickup;
        pickup.record(1, 1).pending_damage = pending;
        pickup.state.settings.logic_version = logic;
        CrateContents contents{};
        contents.kind = CrateKind::HEALTH;
        contents.health = 25;
        pickup.drop(contents);
        CHECK(pickup.take() == CrateKind::HEALTH);
        CHECK(pickup.record(1, 1).health == health);
        CHECK(pickup.record(1, 1).pickups_kind_2 == 1);
    }
}

TEST_CASE("a team's weapons crate gives every weapon and empties the leaver's alliance", "[worm pickup]") {
    Pickup pickup;
    CrateContents contents{};
    contents.kind = CrateKind::WEAPONS;
    contents.left_by = 2;
    contents.weapons.at(weapon_index(Weapon::BAZOOKA)) = 2;
    contents.weapons.at(weapon_index(Weapon::DOUBLE_TIME)) = 1;
    pickup.count(1, Weapon::BAZOOKA) = 2;
    pickup.drop(contents);
    bool double_time = false;
    CHECK(pickup.take(&double_time) == CrateKind::WEAPONS);
    CHECK(double_time);
    CHECK(pickup.count(0, Weapon::BAZOOKA) == 2);
    CHECK(pickup.count(1, Weapon::BAZOOKA) == 0);
    CHECK(pickup.record(1, 1).pickups_kind_5 == 1);
    Pickup quiet;
    CrateContents only{};
    only.kind = CrateKind::WEAPONS;
    only.left_by = 2;
    only.weapons.at(weapon_index(Weapon::BAZOOKA)) = 1;
    quiet.drop(only);
    CHECK(quiet.take(nullptr) == CrateKind::WEAPONS);
}

TEST_CASE("a pickup's board line names what was taken", "[worm pickup]") {
    const auto taken_line = [](Pickup& pickup) {
        const auto lines = pickup.events.told<LineQueued>();
        REQUIRE(lines.size() == 1);
        return lines.front().text;
    };
    // A weapon crate: its count and the weapon.
    Pickup weapon;
    weapon.drop(weapon_crate(Weapon::BAZOOKA, 3));
    weapon.take();
    CHECK(taken_line(weapon) == LineText{.kind = LineTextKind::WEAPONS_TAKEN,
                                         .id = static_cast<std::int32_t>(weapon_index(Weapon::BAZOOKA)),
                                         .number = 3,
                                         .shown = 1});
    // A health crate: "+25".
    Pickup health;
    CrateContents healing{};
    healing.kind = CrateKind::HEALTH;
    healing.health = 25;
    health.drop(healing);
    health.take();
    CHECK(taken_line(health) == LineText{.kind = LineTextKind::HEALTH_GAIN, .number = 25});

    // A team's endless supply is named alone from logic version 94.
    for (const std::int32_t version : {94, 93}) {
        Pickup left;
        left.state.settings.logic_version = version;
        CrateContents contents{};
        contents.kind = CrateKind::WEAPONS;
        contents.left_by = 2;
        contents.weapons.at(weapon_index(Weapon::BAZOOKA)) = -1;
        left.drop(contents);
        left.take();
        CHECK(taken_line(left).shown == (version >= 94 ? 0 : 1));
    }
}

TEST_CASE("a crate of no kind is taken for nothing", "[worm pickup]") {
    Pickup pickup;
    const ObjectId id = pickup.drop(CrateContents{});
    CHECK(pickup.take() == CrateKind::NONE);
    CHECK(pickup.gone(id));
    CHECK(pickup.record(1, 1).pickups_kind_1 == 0);
}

TEST_CASE("a crate out of reach, a timed one, or the worm itself is passed over", "[worm pickup]") {
    for (const auto& [x, y] : {std::pair{52, 20}, std::pair{-12, 20}, std::pair{20, 52}, std::pair{20, -12}}) {
        Pickup pickup;
        const ObjectId id = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1), x, y);
        CHECK(pickup.take() == CrateKind::NONE);
        CHECK_FALSE(pickup.gone(id));
    }

    Pickup timed;
    CrateContents contents{};
    contents.kind = CrateKind::TIMED;
    timed.drop(contents);
    CHECK(timed.take() == CrateKind::NONE);
    // The worm on a crate's layer is not a crate to itself.
    Pickup self;
    self.state.world.entities.empty_slot(self.landscape);
    self.worm(1, 1).entity.block.layer = Layer::CRATES;
    CHECK(self.take() == CrateKind::NONE);
}

TEST_CASE("an object of the crates' layers that is no crate is reported", "[worm pickup]") {
    Pickup pickup;
    pickup.add_stone(20, 20, 0, Layer::UNKNOWN_12);
    CHECK(pickup.take() == CrateKind::NONE);
    CHECK(noted(pickup.state, "a worm touching an object of layer 11 or 12 that is no crate"));
}

TEST_CASE("a hidden weapon is drawn as the worm takes it", "[worm pickup]") {
    Pickup pickup;
    pickup.state.setup.weapons.at(weapon_index(Weapon::GRENADE)).crate_payload = 4;
    CrateContents contents{};
    contents.kind = CrateKind::WEAPON;
    contents.hidden = CrateReveal::FROM_CHOICES;
    contents.choice_count = 1;
    contents.choices.at(0) = {.weapon = Weapon::GRENADE, .weight = 1};
    pickup.drop(contents);
    pickup.take();
    CHECK(pickup.count(0, Weapon::GRENADE) == 4);
}

TEST_CASE("the scan repeats while it finds crates from logic version 434", "[worm pickup]") {
    for (const auto& [logic, taken] : {std::pair{500, 2}, std::pair{433, 1}}) {
        Pickup pickup;
        pickup.state.settings.logic_version = logic;
        pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
        pickup.drop(weapon_crate(Weapon::GRENADE, 1));
        CHECK(pickup.take_all() == taken);
    }

    Pickup idle;
    idle.worm(1, 1).block.pickup_scan_pending = 0;
    idle.drop(weapon_crate(Weapon::BAZOOKA, 1));
    CHECK(idle.take_all() == 0);
    Pickup empty;
    CHECK(empty.take_all() == 0);
}

TEST_CASE("in a hidden move a worm's pickup scan claims the crates in reach, but timed ones", "[worm pickup]") {
    Pickup pickup;
    enable_realtime(pickup.state, RealtimeRule{.mode = RealtimeMode::HIDDEN_MOVE, .finish = {}});
    pickup.manager().turn.team = 1;
    pickup.state.realtime.value().phase = HiddenPhase::MOVE;
    const ObjectId weapon = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
    CrateContents contents{};
    contents.kind = CrateKind::TIMED;
    pickup.drop(contents);
    pickup.add_stone(20, 20, 0, Layer::UNKNOWN_12);
    const ObjectId removed = pickup.add_stone(0, 0);
    pickup.state.world.entities.empty_slot(removed);

    CHECK(pickup.take_all() == 0);
    const std::vector<CrateClaim> expected{{.crate = weapon, .team = 1, .frame = 0}};
    CHECK(pickup.state.realtime.value().claims == expected);
    CHECK_FALSE(pickup.gone(weapon));
}

TEST_CASE("a claimed crate is taken wherever the worm is, and a gone or non-crate one gives nothing", "[worm pickup]") {
    const auto claimed = [](Pickup& pickup, ObjectId crate) {
        CrateKind taken = CrateKind::NONE;
        pickup.call(pickup.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
            taken = take_claimed_crate(pickup.worm(1, 1), delivery, crate);
        });
        return taken;
    };

    Pickup pickup;
    const ObjectId crate = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1), 52, 20);
    CHECK(claimed(pickup, crate) == CrateKind::WEAPON);
    CHECK(pickup.gone(crate));
    CHECK(pickup.count(0, Weapon::BAZOOKA) == 1);
    CHECK(claimed(pickup, ObjectId{.value = 999}) == CrateKind::NONE);

    const ObjectId removed = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
    pickup.state.objects.at(removed).removed = true;
    CHECK(claimed(pickup, removed) == CrateKind::NONE);

    const ObjectId stone = pickup.add_stone(20, 20);
    CHECK(claimed(pickup, stone) == CrateKind::NONE);
}

TEST_CASE("a worm landing on a crate takes it instead of landing", "[worm pickup]") {
    Pickup pickup;
    const ObjectId id = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
    EntityBlock& worm = pickup.worm(1, 1).entity.block;
    worm.state = std::to_underlying(WormState::FALLING);
    worm.speed_y = Fixed::from_int(2);
    bool counted = false;
    pickup.call(pickup.worm_id(1, 1), [&](auto&, MatchDelivery& delivery) {
        counted = worm_confirm_hit(pickup.worm(1, 1), id, HitSide::DOWN, delivery);
    });
    CHECK(counted);
    CHECK(pickup.gone(id));
    CHECK(worm.speed_y == Fixed::from_int(2));
}

TEST_CASE("a worm's arc into a crate takes it and stops there", "[worm pickup]") {
    Pickup pickup;
    const ObjectId id = pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
    EntityBlock& worm = pickup.worm(1, 1).entity.block;
    worm.speed_x = Fixed::from_int(2);
    pickup.call(pickup.worm_id(1, 1),
                [&](auto&, MatchDelivery& delivery) { worm_arc_hit(pickup.worm(1, 1), id, delivery); });
    CHECK(pickup.gone(id));
    CHECK(worm.speed_x == Fixed::from_int(2));
}

TEST_CASE("a pickup sounds in the worm's own slot: a donor card's chime, else the collect line", "[worm pickup]") {
    for (const CrateKind kind : {CrateKind::WEAPON, CrateKind::WEAPONS}) {
        Pickup pickup;
        CrateContents contents = weapon_crate(Weapon::BAZOOKA, 1);
        contents.kind = kind;
        contents.left_by = 2;
        pickup.drop(contents);
        static_cast<void>(pickup.take());
        const auto started = pickup.events.told<SoundStarted>();
        REQUIRE_FALSE(started.empty());
        const SoundStarted& sound = started.back();
        CHECK(sound.sound == (kind == CrateKind::WEAPONS ? wh::ids::Sound{wh::ids::EffectSample::DONOR_CARD_COLLECT}
                                                         : wh::ids::Sound{wh::ids::SpeechLine{
                                                               .team = 1, .line = wh::ids::SpeechCategory::COLLECT}}));
        CHECK(sound.slot == SoundSlot{.owner = pickup.worm_id(1, 1), .field = ENTITY_SOUND_FIELD});
        CHECK(sound.volume.raw() == 0x10000);
    }
}

TEST_CASE("from logic version 35 a Russian-speaking team's pickup queues the chime and the line", "[worm pickup]") {
    using wh::ids::EffectSample;
    const wh::ids::Sound line{wh::ids::SpeechLine{.team = 1, .line = wh::ids::SpeechCategory::COLLECT}};

    for (const std::int32_t logic : {35, 34}) {
        CAPTURE(logic);
        Pickup pickup;
        pickup.state.settings.logic_version = logic;
        pickup.state.setup.russian_speech.at(0) = true;
        pickup.drop(weapon_crate(Weapon::BAZOOKA, 1));
        pickup.events.events.clear();
        static_cast<void>(pickup.take());
        const auto queued = pickup.events.told<SoundQueued>();
        const auto started = pickup.events.told<SoundStarted>();

        if (logic >= 35) {
            REQUIRE(queued.size() == 2);
            CHECK(queued[0].sound == wh::ids::Sound{EffectSample::COLLECT});
            CHECK(queued[1].sound == line);

            for (const SoundQueued& sound : queued) {
                CHECK(sound.priority == 8);
                CHECK(sound.source.object == pickup.worm_id(1, 1));
            }

            CHECK(std::ranges::none_of(started, [&](const SoundStarted& sound) { return sound.sound == line; }));
        } else {
            CHECK(queued.empty());
            REQUIRE_FALSE(started.empty());
            CHECK(started.back().sound == line);
        }
    }

    // A team's weapons crate chimes in the worm's slot all the same.
    Pickup donor;
    donor.state.setup.russian_speech.at(0) = true;
    CrateContents contents = weapon_crate(Weapon::BAZOOKA, 1);
    contents.kind = CrateKind::WEAPONS;
    contents.left_by = 2;
    donor.drop(contents);
    donor.events.events.clear();
    static_cast<void>(donor.take());
    CHECK(donor.events.told<SoundQueued>().empty());
    REQUIRE_FALSE(donor.events.told<SoundStarted>().empty());
    CHECK(donor.events.told<SoundStarted>().back().sound == wh::ids::Sound{EffectSample::DONOR_CARD_COLLECT});
}
