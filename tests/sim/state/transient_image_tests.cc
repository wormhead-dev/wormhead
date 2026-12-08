// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/state/transient_image.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

using namespace wh::sim;
using wh::math::Fixed;

namespace {

// The manager with two teams, a worm and the landscape entity in the world,
// and an empty slot in the world's list.
struct Fixture {
    MatchState state{};
    ObjectId first_team;
    ObjectId second_team;
    ObjectId worm;
    ObjectId landscape;

    Fixture() {
        const ObjectId root = state.objects.add_root(Manager{});
        landscape = state.objects.add(root, LandscapeEntity{});
        first_team = state.objects.add(root, Team{});
        second_team = state.objects.add(root, Team{});
        worm = state.objects.add(first_team, Worm{});
        state.world.entities.append(landscape);
        state.world.entities.append(worm);
        state.world.entities.append(state.objects.add(root, Gravestone{}));
        state.world.entities.empty_slot(state.world.entities[2]);
    }

    Team& team(ObjectId id) { return state.objects.get<Team>(id); }

    Worm& the_worm() { return state.objects.get<Worm>(worm); }
};

}  // namespace

TEST_CASE("the image names the entities by their place in the world's list", "[transient]") {
    Fixture fixture;
    fixture.state.transient.drowning_worms = 2;
    fixture.state.transient.collision_cache = {
        .entity = fixture.worm, .shape = 3, .collides_with = 4, .x = Fixed::from_int(5), .y = Fixed::from_int(6)};
    fixture.the_worm().entity.broadphase_overlap = true;
    fixture.team(fixture.second_team).transient.aim_weapon = Weapon::CLUSTER_BOMB;

    const TransientImage image = transient_of(fixture.state);
    CHECK(image.fields.drowning_worms == 2);
    CHECK(image.fields.collision_cache.entity == NO_OBJECT);
    CHECK(image.fields.collision_cache.shape == 3u);
    CHECK(image.cache_entity == 1);
    CHECK(image.overlaps == std::vector<std::uint8_t>{0, 1, 2});
    REQUIRE(image.teams.size() == 2);
    CHECK(image.teams[1].aim_weapon == Weapon::CLUSTER_BOMB);

    // Into a fresh state with the same lists, the image puts back what it took.
    Fixture other;
    apply_transient(other.state, image);
    CHECK(other.state.transient.collision_cache.entity == other.worm);
    CHECK(other.state.transient.collision_cache.x == Fixed::from_int(5));
    CHECK(other.the_worm().entity.broadphase_overlap);
    CHECK(other.team(other.second_team).transient.aim_weapon == Weapon::CLUSTER_BOMB);
    CHECK(transient_of(other.state) == image);
}

TEST_CASE("the image takes every kind's broad-phase flag", "[transient]") {
    MatchState state{};
    const ObjectId root = state.objects.add_root(Manager{});
    LandscapeEntity land{};
    land.entity.broadphase_overlap = true;
    Gravestone gravestone{};
    gravestone.entity.broadphase_overlap = true;
    Projectile projectile{};
    projectile.entity.broadphase_overlap = true;
    state.world.entities.append(state.objects.add(root, land));
    state.world.entities.append(state.objects.add(root, gravestone));
    state.world.entities.append(state.objects.add(root, projectile));
    state.world.entities.append(state.objects.add(root, Gravestone{}));
    CHECK(transient_of(state).overlaps == std::vector<std::uint8_t>{1, 1, 1, 0});
}

TEST_CASE("without a cached entity the cache's other fields are left out", "[transient]") {
    Fixture fixture;
    fixture.state.transient.collision_cache.shape = 9;
    fixture.state.transient.collision_cache.entity = NO_OBJECT;
    const TransientImage image = transient_of(fixture.state);
    CHECK(image.cache_entity == -1);
    CHECK(image.fields.collision_cache == CollisionCache{});
}

TEST_CASE("an image with more teams or flags than the state fills what the state has", "[transient]") {
    Fixture fixture;
    TransientImage image = transient_of(fixture.state);
    image.teams.resize(3);
    image.teams[0].stopped_shots = 11;
    image.overlaps.push_back(1);
    apply_transient(fixture.state, image);
    CHECK(fixture.team(fixture.first_team).transient.stopped_shots == 11);

    // A removed team is skipped on both sides.
    fixture.state.objects.remove(fixture.first_team);
    CHECK(transient_of(fixture.state).teams.size() == 1);
}

TEST_CASE("the image's values carry names both ways", "[transient]") {
    Fixture fixture;
    fixture.state.transient.lines.long_hold[3] = 1;
    fixture.state.transient.standings.teams[2].drop_velocity = -5;
    fixture.state.transient.collision_cache.x = Fixed::from_raw(-3);
    fixture.state.transient.collision_cache.entity = fixture.worm;
    fixture.team(fixture.first_team).transient.weapon_traits.uses_cursor = 1;
    const TransientImage image = transient_of(fixture.state);
    const std::vector<NamedValue> values = describe(image);
    const auto value_of = [&](const std::string& name) {
        const auto found = std::ranges::find(values, name, &NamedValue::first);
        REQUIRE(found != values.end());
        return found->second;
    };
    CHECK(value_of("board line 3 long hold") == 1);
    CHECK(value_of("panel alliance 2 teams drop velocity") == -5);
    CHECK(value_of("collision cache x") == -3);
    CHECK(value_of("team 1 uses cursor") == 1);
    CHECK(value_of("team 2 aim weapon") == 0);

    TransientImage copy;
    copy.teams.resize(image.teams.size());
    std::vector<NamedValue> with_extra = values;
    with_extra.emplace_back("no such field", 1);
    const std::vector<std::string> unknown = assign(copy, with_extra);
    CHECK(unknown == std::vector<std::string>{"no such field"});
    CHECK(copy.fields == image.fields);
    CHECK(copy.teams == image.teams);
}

TEST_CASE("the camera's boxes are named and compared; its level and the aim's place are not", "[transient]") {
    Fixture fixture;
    fixture.state.transient.camera_focus.by_reason[6].left = Fixed::from_int(7);
    fixture.state.transient.camera_focus.set.used = 1;
    const TransientImage image = transient_of(fixture.state);
    const std::vector<NamedValue> values = describe(image);
    const auto named = [&](const std::string& name) {
        return std::ranges::find(values, name, &NamedValue::first) != values.end();
    };
    CHECK(named("camera reason 6 box left"));
    CHECK(named("camera set box used"));
    CHECK(named("team 1 aim shown"));
    CHECK(named("cursor x"));
    CHECK(named("cursor y"));
    CHECK_FALSE(named("camera level"));

    TransientImage moved = image;
    moved.fields.camera_focus.level = 9;
    CHECK(moved == image);
    moved.fields.cursor.x = Fixed::from_int(3);
    CHECK_FALSE(moved == image);
    moved = image;
    moved.fields.camera_focus.by_reason[6].used = 1;
    CHECK_FALSE(moved == image);
    moved = image;
    moved.fields.camera_focus.set.used = 0;
    CHECK_FALSE(moved == image);

    for (int field = 0; field < 4; ++field) {
        CAPTURE(field);
        TeamTransient team = image.teams[0];

        if (field == 0) {
            team.weapon_traits.shows_fuse = 1;
        } else if (field == 1) {
            team.stopped_shots = 1;
        } else if (field == 2) {
            team.aim_weapon = Weapon::BAZOOKA;
        } else {
            team.aim_shown = 1;
        }

        CHECK_FALSE(team == image.teams[0]);
    }
}

TEST_CASE("a state without objects has no teams to give or take", "[transient]") {
    MatchState empty{};
    empty.transient.crate_count = 4;
    const TransientImage image = transient_of(empty);
    CHECK(image.teams.empty());
    CHECK(image.overlaps.empty());
    CHECK(image.fields.crate_count == 4);

    const Fixture fixture;
    MatchState other{};
    apply_transient(other, transient_of(fixture.state));
    CHECK(other.transient == transient_of(fixture.state).fields);
}

TEST_CASE("the teams of a removed manager are left out of the image", "[transient]") {
    Fixture fixture;
    fixture.team(fixture.first_team).transient.aim_weapon = Weapon::MORTAR;
    fixture.state.objects.remove(fixture.state.objects.root());
    // The manager keeps its children; they are marked removed with it.
    CHECK(transient_of(fixture.state).teams.empty());
}

TEST_CASE("the image carries a worm's look request by its place in the world's list", "[transient]") {
    Fixture fixture;
    CHECK(transient_of(fixture.state).looks == std::vector<std::uint8_t>{0, 0, 0});
    fixture.the_worm().look_requested = 1;
    TransientImage image = transient_of(fixture.state);
    CHECK(image.looks == std::vector<std::uint8_t>{0, 1, 0});
    Fixture other;
    apply_transient(other.state, image);
    CHECK(other.the_worm().look_requested == 1);
    // An image without the requests leaves the worm's; one with them sets it.
    image.looks.clear();
    image.looks.push_back(0);
    apply_transient(fixture.state, image);
    CHECK(fixture.the_worm().look_requested == 1);
    image.looks = {0, 0, 0};
    apply_transient(fixture.state, image);
    CHECK(fixture.the_worm().look_requested == 0);
}

TEST_CASE("an image with fewer flags or teams than the state leaves the rest alone", "[transient]") {
    Fixture fixture;
    fixture.the_worm().entity.broadphase_overlap = true;
    fixture.team(fixture.second_team).transient.aim_weapon = Weapon::AXE;
    TransientImage image = transient_of(fixture.state);
    image.overlaps.clear();
    image.teams.resize(1);
    image.teams[0].aim_weapon = Weapon::HOMING_PIGEON;
    apply_transient(fixture.state, image);
    CHECK(fixture.the_worm().entity.broadphase_overlap);
    CHECK(fixture.team(fixture.first_team).transient.aim_weapon == Weapon::HOMING_PIGEON);
    CHECK(fixture.team(fixture.second_team).transient.aim_weapon == Weapon::AXE);

    // A team that has left the manager's children takes no place in the
    // order: the image's first team goes to the one still there.
    fixture.state.objects.remove(fixture.first_team);
    image.teams[0].aim_weapon = Weapon::SHEEP_LAUNCHER;
    apply_transient(fixture.state, image);
    CHECK(fixture.team(fixture.second_team).transient.aim_weapon == Weapon::SHEEP_LAUNCHER);
}

TEST_CASE("only the values named are set, each to the width of its field", "[transient]") {
    Fixture fixture;
    fixture.state.transient.drowning_worms = 2;
    TransientImage image = transient_of(fixture.state);
    const std::vector<NamedValue> values{{"lose-control timer", -5},
                                         {"replay wanted", 6},
                                         {"announce pending", 0x107},
                                         {"collision cache x", -8},
                                         {"team 2 aim weapon", 11}};
    CHECK(assign(image, values).empty());
    CHECK(image.fields.lose_control_timer == -5);
    CHECK(image.fields.replay_wanted == 6u);
    // A byte keeps the value's low byte.
    CHECK(image.fields.announce_pending == 7);
    CHECK(image.fields.collision_cache.x == Fixed::from_raw(-8));
    CHECK(image.teams[1].aim_weapon == Weapon::SHOTGUN);
    // What is not named keeps its value.
    CHECK(image.fields.drowning_worms == 2);
    CHECK(image.teams[0].aim_weapon == Weapon::NONE);
}

TEST_CASE("the placement generator travels by name as its whole state", "[transient]") {
    Fixture fixture;
    fixture.state.transient.placement_random = wh::math::Lcg(0xFEDCBA98u);
    const TransientImage image = transient_of(fixture.state);
    const std::vector<NamedValue> values = describe(image);
    const auto found = std::ranges::find(values, std::string("placement random"), &NamedValue::first);
    REQUIRE(found != values.end());
    CHECK(found->second == 0xFEDCBA98);

    TransientImage copy;
    copy.teams.resize(image.teams.size());
    CHECK(assign(copy, values).empty());
    CHECK(copy.fields.placement_random == wh::math::Lcg(0xFEDCBA98u));
    CHECK(copy.fields == image.fields);
}
