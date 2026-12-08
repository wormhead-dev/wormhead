// SPDX-License-Identifier: GPL-3.0-or-later
// The crate after a turn: the bag's kind, the drop point, the weighted
// weapon lists, hidden crates, the rare super weapon and the health crate;
// the Crate Shower's crates, and the scheme's every 250 frames.
#include <manager/crate_drop.hh>
#include <manager/lines.hh>
#include <match/draws.hh>
#include <objects/drop_point.hh>

#include <wh/math/random.hh>
#include <wh/sim/events/line_queued.hh>
#include <wh/sim/events/sound.hh>
#include <wh/sim/messages/status_line.hh>

#include <support/test_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <iterator>
#include <optional>
#include <string_view>
#include <tuple>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;
using testing::TestMatch;
using wh::math::Fixed;

namespace {

// Teams 1 and 2 on a 64 pixel square map, ground from row 50 and the water
// at row 60, logic version 500, crates up to 5 and the bag holding `token`.
struct Drops : TestMatch {
    explicit Drops(std::uint32_t token = 1) : TestMatch({1, 1}) {
        state.settings.logic_version = 500;
        state.settings.crate_limit = 5;
        state.setup.weapon_rules_version = 500;
        state.setup.map_width = 64;
        state.setup.map_height = 64;
        state.data.frame.water_level = 60;
        state.data.frame.frame = 20000;
        CollisionMask& mask = state.landscape.mask;
        mask.width = 64;
        mask.height = 64;
        mask.stride = 8;
        mask.rows.assign(std::size_t{8} * 64, 0);
        std::fill(mask.rows.begin() + std::ptrdiff_t{400}, mask.rows.end(), std::uint8_t{0xFF});
        EventListener launcher{};
        launcher.keys = {.first = 0, .second = 25};
        state.objects.add(root, launcher);
        state.data.handles.free_slots[0] = 9;
        state.data.handles.free_slot_count = 1;
        set_alliance(2, 1);
        ShuffleBag& bag = state.data.random.bags[6];
        bag.remaining = 1;
        bag.entries[0] = token;
    }

    bool drop(bool announce = false, std::int32_t team = 1) {
        bool dropped = false;
        call(root, [&](auto&, MatchDelivery& delivery) { dropped = drop_crate(delivery, team, announce); });
        return dropped;
    }

    // The new crate's contents.
    const CrateContents& contents() {
        for (auto node = state.objects.begin(); node != state.objects.end(); ++node) {
            if (const auto* crate = std::get_if<Crate>(&node->kind)) {
                return crate->block.contents;
            }
        }

        FAIL("no crate");
        static const CrateContents NONE{};
        return NONE;
    }

    // A weapon the team may have, of this weight in crates and payload.
    void weigh(Weapon weapon, std::int32_t weight, std::int32_t payload = 1) {
        WeaponDef& def = state.setup.weapons.at(weapon_index(weapon));
        def.drop_weight = weight;
        def.crate_payload = payload;
    }

    // A Crate Shower of `left` crates, due this frame, and the crate bag
    // (pair 2) holding `weapon`.
    void shower(std::uint32_t left, std::int32_t weapon) {
        ManagerTurnBlock& turn = manager().turn;
        turn.crate_shower_left = left;
        turn.crate_shower_timer_ms = 20;
        ShuffleBag& bag = state.data.random.bags[4];
        bag.remaining = 1;
        bag.entries[0] = static_cast<std::uint32_t>(weapon);
    }

    void shower_frame() {
        call(root, [](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                shower_crate(object, delivery);
            }
        });
    }

    [[nodiscard]] bool noted(std::string_view part) const {
        return std::ranges::find(state.unported.parts, part) != state.unported.parts.end();
    }

    // The scheme's drop every 250 frames, over a map `width` pixels wide
    // (the ground from row 50), with the scheduler's next team team 1 and
    // handles for four crates.
    void periodic(std::int32_t width) {
        state.setup.map_width = width;
        CollisionMask& mask = state.landscape.mask;
        mask.width = width;
        mask.stride = static_cast<std::size_t>(width) / 8;
        mask.rows.assign(mask.stride * 64, 0);
        std::fill(mask.rows.begin() + static_cast<std::ptrdiff_t>(mask.stride * 50), mask.rows.end(),
                  std::uint8_t{0xFF});
        ManagerTurnBlock& turn = manager().turn;
        turn.scheduler_team_count = 2;
        turn.cursors.teams[0] = 1;
        turn.cursors.teams[1] = 2;

        for (std::uint32_t slot = 0; slot < 4; ++slot) {
            state.data.handles.free_slots[slot] = 9 + slot;
        }

        state.data.handles.free_slot_count = 4;
        weigh(Weapon::BAZOOKA, 10);
    }

    void periodic_frame() {
        call(root, [](auto& object, MatchDelivery& delivery) {
            if constexpr (std::is_same_v<std::remove_cvref_t<decltype(object)>, Manager>) {
                drop_periodic_crates(object, delivery);
            }
        });
    }

    // The first crate on the map.
    Crate& crate() {
        for (auto node = state.objects.begin(); node != state.objects.end(); ++node) {
            if (auto* found = std::get_if<Crate>(&node->kind)) {
                return *found;
            }
        }

        FAIL("no crate");
        return std::get<Crate>(state.objects.begin()->kind);
    }

    [[nodiscard]] std::size_t crates() const {
        return static_cast<std::size_t>(std::ranges::count_if(
            state.objects, [](const auto& node) { return !node.removed && std::holds_alternative<Crate>(node.kind); }));
    }

    // The draws a drop makes from the match's generator.
    [[nodiscard]] std::uint32_t after(int draws) const {
        wh::math::MatchRandom random(state.data.random.match_random);

        for (int draw = 0; draw < draws; ++draw) {
            random.next(state.data.frame.frame);
        }

        return random.state();
    }
};

}  // namespace

TEST_CASE("a weapon crate falls with a weapon drawn by weight", "[crate drop]") {
    Drops drops;
    drops.weigh(Weapon::BAZOOKA, 10, 3);
    const std::uint32_t expected = drops.after(3);
    CHECK(drops.drop());
    CHECK(drops.state.data.random.match_random == expected);
    const CrateContents& contents = drops.contents();
    CHECK(contents.kind == CrateKind::WEAPON);
    CHECK(contents.weapon == Weapon::BAZOOKA);
    CHECK(contents.amount == 3);
    // Over a map without a border it falls from above it, its parachute open.
    CHECK(contents.drop_y == Fixed::from_int(19 - 256));
    const ManagerTurnBlock& turn = drops.manager().turn;
    CHECK(turn.drops == 1);
    CHECK(turn.drop_announced == 1u);
    CHECK(drops.state.data.frame.physics_countdown == 12);
}

TEST_CASE("with no next team no crate falls and nothing is drawn", "[crate drop]") {
    Drops drops;
    const std::uint32_t before = drops.state.data.random.match_random;
    CHECK_FALSE(drops.drop(false, 0));
    CHECK(drops.state.data.random.match_random == before);
    CHECK(drops.manager().turn.drops == 0);
}

TEST_CASE("a crate near the map's top falls with its parachute closed", "[crate drop]") {
    Drops drops;
    drops.state.setup.has_border = true;
    drops.weigh(Weapon::BAZOOKA, 10);
    CHECK(drops.drop());
    CHECK(drops.contents().drop_y == Fixed::from_int(19));
}

TEST_CASE("the line said with a drop draws again", "[crate drop]") {
    Drops drops;
    drops.weigh(Weapon::BAZOOKA, 10);
    const std::uint32_t expected = drops.after(4);
    CHECK(drops.drop(true));
    CHECK(drops.state.data.random.match_random == expected);
}

TEST_CASE("an announced drop's line is picked from its kind's list", "[crate drop]") {
    for (const auto& [token, list] :
         {std::pair{1u, WEAPON_CRATE_LIST}, std::pair{2u, HEALTH_CRATE_LIST}, std::pair{4u, UTILITY_CRATE_LIST}}) {
        CAPTURE(token);
        Drops drops(token);
        drops.state.settings.crate_health = 25;
        drops.weigh(Weapon::LOWGRAVITY, 10);
        drops.weigh(Weapon::GRENADE, 10);
        CHECK(drops.drop(true));
        const auto lines = drops.events.told<LineQueued>();
        REQUIRE(lines.size() == 1);
        CHECK(lines[0].text.kind == LineTextKind::LIST);
        CHECK(lines[0].text.id == list);
    }
}

TEST_CASE("a dropped crate other than health clacks on the screen at priority 8, announced or not", "[crate drop]") {
    for (const std::uint32_t token : {1u, 2u, 4u, 7u}) {
        for (const bool announce : {false, true}) {
            CAPTURE(token, announce);
            Drops drops(token);
            drops.state.settings.crate_health = 25;
            drops.weigh(Weapon::LOWGRAVITY, 10);
            drops.weigh(Weapon::GRENADE, 10);
            CHECK(drops.drop(announce));
            std::vector<SoundQueued> clacks;
            std::ranges::copy_if(drops.events.told<SoundQueued>(), std::back_inserter(clacks),
                                 [](const SoundQueued& sound) {
                                     return sound.sound == wh::ids::Sound{wh::ids::EffectSample::SHOTGUN_RELOAD};
                                 });
            REQUIRE(clacks.size() == (token == 2 ? 0u : 1u));

            if (clacks.empty()) {
                continue;
            }

            CHECK(clacks[0].priority == 8);
            CHECK(clacks[0].volume == Fixed::from_int(1));
            CHECK(clacks[0].source.from == Heard::SCREEN);
        }
    }
}

TEST_CASE("a utility crate draws among the utilities, a weapon crate among the others", "[crate drop]") {
    for (const auto& [token, weapon] : {std::pair{4u, Weapon::LOWGRAVITY}, std::pair{1u, Weapon::GRENADE}}) {
        Drops drops(token);
        drops.weigh(Weapon::LOWGRAVITY, 10);
        drops.weigh(Weapon::GRENADE, 10);
        CHECK(drops.drop());
        CHECK(drops.contents().weapon == weapon);
        CHECK(drops.contents().kind == static_cast<CrateKind>(token));
    }
}

TEST_CASE("the plain list leaves out super weapons, the withheld sheep and what the team may not have",
          "[crate drop]") {
    // Each leaves only the Grenade on the list.
    const auto only_grenade = [](const std::function<void(Drops&)>& change, Weapon other) {
        Drops drops;
        drops.weigh(Weapon::GRENADE, 1);
        drops.weigh(other, 1000);
        change(drops);
        CHECK(drops.drop());
        CHECK(drops.contents().weapon == Weapon::GRENADE);
    };
    only_grenade([](Drops&) {}, Weapon::ARMAGEDDON);
    only_grenade([](Drops&) {}, Weapon::AQUA_SHEEP);
    only_grenade([](Drops& drops) { drops.state.settings.withholds_super_sheep = true; }, Weapon::SUPER_SHEEP);
    only_grenade(
        [](Drops& drops) { drops.state.data.teams.inventories[0].counts.at(weapon_index(Weapon::BAZOOKA)) = -1; },
        Weapon::BAZOOKA);
    // A delay holds it back; with a turn played a delay of 1 does not.
    only_grenade(
        [](Drops& drops) { drops.state.data.teams.inventories[0].flags.at(weapon_index(Weapon::BAZOOKA)) = 1; },
        Weapon::BAZOOKA);
    only_grenade(
        [](Drops& drops) {
            drops.state.data.teams.inventories[0].flags.at(weapon_index(Weapon::BAZOOKA)) = 2;
            drops.state.data.alliance_turns[0] = 1;
        },
        Weapon::BAZOOKA);
    only_grenade(
        [](Drops& drops) {
            drops.state.data.teams.inventories[0].flags.at(weapon_index(Weapon::BAZOOKA)) = 1;
            drops.state.data.alliance_turns[0] = 1;
            drops.state.settings.logic_version = 405;
        },
        Weapon::BAZOOKA);
    Drops played;
    played.weigh(Weapon::BAZOOKA, 1000);
    played.state.data.teams.inventories[0].flags.at(weapon_index(Weapon::BAZOOKA)) = 1;
    played.state.data.alliance_turns[0] = 1;
    CHECK(played.drop());
    CHECK(played.contents().weapon == Weapon::BAZOOKA);
}

TEST_CASE("the scheme's option bit 2 gives the sheep a weight of 400", "[crate drop]") {
    // Read from a hidden crate's list.
    for (const auto& [shift, options, weight] : {std::tuple{1, 4, 400}, std::tuple{0, 4, 7}, std::tuple{1, 0, 7}}) {
        Drops drops;
        drops.state.settings.hidden_crates = true;
        drops.weigh(Weapon::SHEEP, 7);
        drops.state.data.random.excluded_drop_kind_shift = shift;
        drops.state.settings.weapon_options = static_cast<std::uint8_t>(options);
        CHECK(drops.drop());
        const CrateContents& contents = drops.contents();
        const auto sheep = std::ranges::find(contents.choices, Weapon::SHEEP, &CrateChoice::weapon);
        REQUIRE(sheep != contents.choices.end());
        CHECK(sheep->weight == weight);
    }
}

TEST_CASE("no weapon to draw, no drop point, a full map or an empty bag drop nothing", "[crate drop]") {
    Drops empty_list;
    CHECK_FALSE(empty_list.drop());
    Drops no_place;
    no_place.state.landscape.mask.rows.assign(std::size_t{8} * 64, 0);
    no_place.weigh(Weapon::BAZOOKA, 10);
    CHECK_FALSE(no_place.drop());
    Drops full;
    full.state.transient.crate_count = 5;
    CHECK_FALSE(full.drop());
    Drops bagless;
    bagless.state.data.random.bags[6].remaining = 0;
    CHECK_FALSE(bagless.drop());
    Drops nothing(0);
    CHECK_FALSE(nothing.drop());
}

TEST_CASE("another token drops an empty crate", "[crate drop]") {
    Drops drops(7);
    CHECK(drops.drop());
    CHECK(drops.contents().kind == CrateKind::NONE);
    CHECK(drops.manager().turn.drops == 1);
}

TEST_CASE("a health crate heals by the scheme's amount, but not near sudden death", "[crate drop]") {
    Drops drops(2);
    drops.state.settings.crate_health = 25;
    CHECK(drops.drop());
    CHECK(drops.contents().kind == CrateKind::HEALTH);
    CHECK(drops.contents().health == 25);
    // A health crate is not counted among the drops.
    CHECK(drops.manager().turn.drops == 0);

    for (const auto field : {&ManagerTurnBlock::sudden_death_turns, &ManagerTurnBlock::sudden_death}) {
        Drops late(2);
        late.manager().turn.*field = 1;
        CHECK_FALSE(late.drop());
    }
}

TEST_CASE("under the scheme's hidden crates the list itself goes in", "[crate drop]") {
    Drops drops;
    drops.state.settings.hidden_crates = true;
    drops.weigh(Weapon::BAZOOKA, 10);
    drops.weigh(Weapon::GRENADE, 20);
    const std::uint32_t expected = drops.after(2);
    CHECK(drops.drop());
    CHECK(drops.state.data.random.match_random == expected);
    const CrateContents& contents = drops.contents();
    CHECK(contents.hidden == CrateReveal::FROM_CHOICES);
    CHECK(contents.choice_count == 2);
    // In the weapons' order.
    CHECK(contents.choices.at(0).weapon == Weapon::BAZOOKA);
    CHECK(contents.choices.at(1).weight == 20);
    Drops empty;
    empty.state.settings.hidden_crates = true;
    CHECK_FALSE(empty.drop());
}

namespace {

// Five drops so far and none rich, the super weapons available, long
// enough since the last rich drop, and a roll whose bits 16..18 are clear
// (or, not `lucky`, set).
void make_rich(Drops& drops, bool lucky = true) {
    ManagerTurnBlock& turn = drops.manager().turn;
    turn.drops = 5;
    drops.state.settings.super_weapons_available = true;

    for (std::uint32_t seed = 0;; ++seed) {
        // The bag's draw and the drop point's come first.
        wh::math::MatchRandom random(seed);
        random.next(drops.state.data.frame.frame);
        random.next(drops.state.data.frame.frame);

        if (((random.next(drops.state.data.frame.frame) & 0x70000) == 0) == lucky) {
            drops.state.data.random.match_random = seed;
            return;
        }
    }
}

}  // namespace

TEST_CASE("now and then a super weapon falls instead", "[crate drop]") {
    Drops drops;
    make_rich(drops);
    drops.weigh(Weapon::ARMAGEDDON, 10, 1);
    drops.weigh(Weapon::BAZOOKA, 1000);
    CHECK(drops.drop());
    CHECK(drops.contents().weapon == Weapon::ARMAGEDDON);
    CHECK(drops.contents().kind == CrateKind::WEAPON);
    const ManagerTurnBlock& turn = drops.manager().turn;
    CHECK(turn.rich_drops == 1);
    CHECK(turn.rich_drop_frame == 20000u);
    CHECK(turn.drops == 5);
}

TEST_CASE("the rare super weapon waits for five drops each, the scheme, time and luck", "[crate drop]") {
    const auto rich = [](const std::function<void(Drops&)>& change) {
        Drops drops;
        make_rich(drops);
        drops.weigh(Weapon::ARMAGEDDON, 10);
        drops.weigh(Weapon::BAZOOKA, 10);
        change(drops);
        CHECK(drops.drop());
        return drops.contents().weapon == Weapon::ARMAGEDDON;
    };
    CHECK(rich([](Drops&) {}));
    CHECK_FALSE(rich([](Drops& drops) { drops.manager().turn.drops = 4; }));
    CHECK_FALSE(rich([](Drops& drops) { drops.state.settings.super_weapons_available = false; }));
    CHECK_FALSE(rich([](Drops& drops) { drops.manager().turn.rich_drop_frame = 11000; }));
    CHECK_FALSE(rich([](Drops& drops) { make_rich(drops, false); }));
}

TEST_CASE("the rich list weighs what the team may have, and raised sheep four times from 490", "[crate drop]") {
    // A super weapon of no weight is left out.
    Drops weightless;
    make_rich(weightless);
    weightless.weigh(Weapon::ARMAGEDDON, 0);
    CHECK_FALSE(weightless.drop());

    // One the team may not have is left out from logic version 406.
    for (const auto& [logic, kept] : {std::pair{500, false}, std::pair{405, true}}) {
        Drops drops;
        make_rich(drops);
        drops.state.settings.logic_version = logic;
        drops.weigh(Weapon::ARMAGEDDON, 10);
        drops.state.data.teams.inventories[0].counts.at(weapon_index(Weapon::ARMAGEDDON)) = -1;
        CHECK(drops.drop() == kept);
    }

    // A negative weight is no choice.
    Drops negative;
    make_rich(negative);
    negative.weigh(Weapon::ARMAGEDDON, -5);
    CHECK_FALSE(negative.drop());

    // The Sheep Strike raised: 400 before 490, four times its weight from it.
    for (const auto& [logic, weight] : {std::pair{489, 400}, std::pair{490, 28}}) {
        Drops drops;
        make_rich(drops);
        drops.state.settings.hidden_crates = true;
        drops.state.settings.logic_version = logic;
        drops.state.data.random.excluded_drop_kind_shift = 1;
        drops.state.settings.weapon_options = 4;
        drops.weigh(Weapon::SHEEP_STRIKE, 7);
        CHECK(drops.drop());
        CHECK(drops.contents().choices.at(0).weight == weight);
    }

    // Under hidden crates a rich list goes in too.
    Drops hidden;
    make_rich(hidden);
    hidden.state.settings.hidden_crates = true;
    hidden.weigh(Weapon::ARMAGEDDON, 10);
    CHECK(hidden.drop());
    CHECK(hidden.contents().hidden == CrateReveal::FROM_CHOICES);
}

TEST_CASE("a crate shower drops a crate from the bag every 4000 ms on the bottom of a free place", "[crate drop]") {
    Drops drops;
    drops.weigh(Weapon::BAZOOKA, 10, 3);
    drops.shower(3, std::to_underlying(Weapon::BAZOOKA));
    // The same place and draws on a twin match.
    Drops twin;
    const std::optional<DropPoint> point = find_drop_point(twin.state, false, true);
    REQUIRE(point);
    static_cast<void>(draw_match_random(twin.state));
    drops.shower_frame();
    REQUIRE(drops.crates() == 1);
    const CrateContents& contents = drops.contents();
    CHECK(contents.kind == CrateKind::WEAPON);
    CHECK(contents.weapon == Weapon::BAZOOKA);
    CHECK(contents.amount == 3);
    CHECK(contents.hidden == CrateReveal::KNOWN);
    CHECK(contents.drop_x == point.value().x);
    CHECK(contents.drop_y == point.value().y);
    CHECK(drops.state.data.random.match_random == twin.state.data.random.match_random);
    const ManagerTurnBlock& turn = drops.manager().turn;
    CHECK(turn.crate_shower_left == 2u);
    CHECK(turn.crate_shower_timer_ms == 4000);
    CHECK(drops.state.transient.crate_count == 1);
    // Nothing is said, and from logic version 484 the physics is not held.
    CHECK(turn.drop_announced == 0u);
    CHECK(drops.state.data.frame.physics_countdown == 0);
    // The next frame only counts the time down.
    drops.shower_frame();
    CHECK(turn.crate_shower_timer_ms == 3980);
    CHECK(drops.crates() == 1);
}

TEST_CASE("a crate shower ignores the scheme's crate limit", "[crate drop]") {
    Drops drops;
    drops.state.transient.crate_count = 5;
    drops.shower(1, std::to_underlying(Weapon::BAZOOKA));
    drops.shower_frame();
    CHECK(drops.crates() == 1);
    CHECK(drops.manager().turn.crate_shower_left == 0u);
}

TEST_CASE("under the scheme's hidden contents a shower's crate is of its weapon's kind, drawn later", "[crate drop]") {
    for (const auto& [weapon, kind] :
         {std::pair{Weapon::BAZOOKA, CrateKind::WEAPON}, std::pair{Weapon::CRATE_SHOWER, CrateKind::UTILITY}}) {
        CAPTURE(weapon);
        Drops drops;
        drops.state.settings.hidden_crates = true;
        drops.weigh(weapon, 10, 3);
        drops.shower(2, std::to_underlying(weapon));
        drops.shower_frame();
        const CrateContents& contents = drops.contents();
        CHECK(contents.kind == kind);
        CHECK(contents.hidden == CrateReveal::FROM_BAG);
        CHECK(contents.weapon == Weapon::NONE);
        CHECK(contents.amount == 0);
    }
}

TEST_CASE("below logic version 484 a crate shower keeps the physics running", "[crate drop]") {
    for (const std::int32_t version : {483, 484}) {
        CAPTURE(version);
        Drops drops;
        drops.state.settings.logic_version = version;
        drops.shower(2, std::to_underlying(Weapon::BAZOOKA));
        drops.manager().turn.crate_shower_timer_ms = 1000;
        drops.shower_frame();
        CHECK(drops.state.data.frame.physics_countdown == (version < 484 ? 12 : 0));
        CHECK(drops.state.transient.lose_control_timer == (version < 484 ? 12 : 0));
        CHECK(drops.crates() == 0);
    }
}

TEST_CASE("a crate shower with no free place ends, and an empty bag or a weapon past the table stops", "[crate drop]") {
    Drops no_place;
    no_place.state.landscape.mask.rows.assign(std::size_t{8} * 64, 0);
    no_place.shower(3, std::to_underlying(Weapon::BAZOOKA));
    const std::uint32_t before = no_place.state.data.random.match_random;
    no_place.shower_frame();
    CHECK(no_place.crates() == 0);
    CHECK(no_place.manager().turn.crate_shower_left == 0u);
    CHECK(no_place.manager().turn.crate_shower_timer_ms == 4000);
    CHECK(no_place.state.data.random.match_random == before);

    Drops bagless;
    bagless.shower(3, 1);
    bagless.state.data.random.bags[4].remaining = 0;
    bagless.shower_frame();
    CHECK(bagless.noted("a division WA.exe faults on (the crate shower's empty bag)"));
    CHECK(bagless.crates() == 0);

    Drops past;
    past.shower(3, static_cast<std::int32_t>(WEAPON_COUNT));
    past.shower_frame();
    CHECK(past.noted("a crate shower's weapon past the table"));
    CHECK(past.crates() == 0);
}

TEST_CASE("the scheme's drop every 250 frames gives the next team an announced crate", "[crate drop]") {
    Drops drops;
    drops.periodic(64);
    // The cursors are only peeked at; an emptied slot in the world's list
    // is passed over.
    const TurnCursors cursors = drops.manager().turn.cursors;
    drops.state.world.entities.append(NO_OBJECT);
    drops.periodic_frame();
    REQUIRE(drops.crates() == 1);
    CHECK(drops.contents().weapon == Weapon::BAZOOKA);
    CHECK(drops.events.told<LineQueued>().size() == 1);
    CHECK(drops.manager().turn.cursors.alliance == cursors.alliance);
    CHECK(drops.manager().turn.cursors.teams == cursors.teams);
    CHECK(drops.manager().turn.drop_announced == 1u);
}

TEST_CASE("nothing falls every 250 frames while a crate moves", "[crate drop]") {
    for (const bool by_list : {false, true}) {
        CAPTURE(by_list);
        Drops drops;
        drops.periodic(640);
        drops.state.settings.early_emulation = by_list;
        drops.periodic_frame();
        REQUIRE(drops.crates() == 1);
        EntityBlock& block = drops.crate().entity.block;

        for (const auto& [speed_x, speed_y] : {std::pair{1, 0}, std::pair{0, -1}}) {
            block.speed_x = Fixed::from_raw(speed_x);
            block.speed_y = Fixed::from_raw(speed_y);
            const std::uint32_t before = drops.state.data.random.match_random;
            drops.periodic_frame();
            CHECK(drops.crates() == 1);
            CHECK(drops.state.data.random.match_random == before);
        }

        // Under SettingsBlock::early_emulation only the crates' list counts;
        // else only what was built as a crate.
        block.layer = Layer::STANDING_WORMS;
        drops.periodic_frame();
        CHECK(drops.crates() == (by_list ? 2U : 1U));
        // A crate at rest does not hold the drop back.
        block.speed_y = {};
        drops.periodic_frame();
        CHECK(drops.crates() == (by_list ? 3U : 2U));
    }
}

TEST_CASE("from emulation bucket 19, or with the early emulation, every 250 frames its count falls", "[crate drop]") {
    struct Case {
        std::int8_t emulation_bucket;
        bool by_list;
        std::uint8_t count;
        std::size_t crates;
        std::size_t lines;
    };

    for (const Case& test : {Case{19, false, 3, 3, 0}, Case{4, true, 3, 3, 3}, Case{4, false, 3, 1, 1},
                             Case{19, false, 0, 1, 1}, Case{0, true, 0, 1, 1}}) {
        CAPTURE(test.emulation_bucket, test.by_list, test.count);
        Drops drops;
        drops.periodic(640);
        drops.state.settings.emulation_bucket = test.emulation_bucket;
        drops.state.settings.early_emulation = test.by_list;
        drops.state.settings.drops_after_shot = test.count;
        drops.periodic_frame();
        CHECK(drops.crates() == test.crates);
        CHECK(drops.events.told<LineQueued>().size() == test.lines);
    }
}

TEST_CASE("with no next team nothing falls every 250 frames", "[crate drop]") {
    Drops drops;
    drops.periodic(64);

    for (TeamRecord& record : drops.state.data.teams.teams) {
        record.eliminated = 1;
    }

    const std::uint32_t before = drops.state.data.random.match_random;
    drops.periodic_frame();
    CHECK(drops.crates() == 0);
    CHECK(drops.state.data.random.match_random == before);
}
