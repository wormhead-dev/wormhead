// SPDX-License-Identifier: GPL-3.0-or-later
// What the object seeding does with the spawn keys before the teams are
// built: the scheme's mines and oil drums, then the thinning
// (objects/placed_objects.hh).
#include <objects/placed_objects.hh>

#include <wh/math/random.hh>

#include <support/synthetic_match.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstdint>
#include <tuple>
#include <utility>
#include <variant>
#include <vector>

using namespace wh::sim;

namespace {

// The match the tests set up, at S3: two teams of four worms. Its scheme
// places no object until a test asks, and then mines; each test gives it
// the spawn keys it needs.
setup::BuiltMatch eight_worms() {
    setup::BuiltMatch built = wh::testing::synthetic_before_tree({.worms_per_team = 4});
    built.settings.placed_objects = 0;
    built.settings.placed_object_kind = PlacedObjects::MINES;
    return built;
}

// Keys at x = 10 * (index + 1), y = 20 + index.
SpawnKeys keys(std::int32_t count, std::int32_t weight = 1) {
    SpawnKeys list;

    for (std::int32_t index = 0; index < count; ++index) {
        list.entries.push_back({.key = (10 * (index + 1)) << 16 | (20 + index), .weight = weight});
    }

    return list;
}

// The tree the objects go under: the manager and the projectiles' listener.
void add_launcher(setup::BuiltMatch& built) {
    const ObjectId root = built.state.objects.add_root(Manager{});
    EventListener listener{};
    listener.keys = {.first = 0, .second = 25};
    built.state.objects.add(root, listener);
    built.state.data.handles.capacity = HANDLE_SLOTS;

    for (std::uint32_t slot = 0; slot < 8; ++slot) {
        built.state.data.handles.free_slots[slot] = slot;
    }

    built.state.data.handles.free_slot_count = 8;
    built.state.settings.max_mines = 8;
}

// What was placed, in order: a mine's fuse, or -2 for a drum, with its key's place (a drum's y where it settled).
struct Placed {
    std::int32_t fuse;
    std::int32_t x;
    std::int32_t y;
    friend bool operator==(const Placed&, const Placed&) = default;
};

std::vector<Placed> placed(const MatchState& state) {
    std::vector<Placed> objects;
    for (const auto& node : state.objects) {
        if (const auto* mine = std::get_if<Mine>(&node.kind)) {
            objects.push_back({mine->block.fuse_ms, mine->entity.block.x.whole(), mine->block.launch.y.whole()});
        } else if (const auto* drum = std::get_if<OilDrum>(&node.kind)) {
            objects.push_back({-2, drum->entity.block.x.whole(), drum->entity.block.y.whole()});
        }
    }

    return objects;
}

}  // namespace

TEST_CASE("the scheme's mines take keys in order: the last, the first, then one drawn", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    add_launcher(built);
    built.settings.placed_objects = 3;
    built.settings.spawn_keys_in_order = 1;
    built.settings.placed_mine_fuse = 2;
    built.state.spawn_keys = keys(11);
    const wh::math::Lcg before = built.state.transient.placement_random;
    seed_spawns(built.state, built.settings);
    const std::vector<Placed> objects = placed(built.state);
    REQUIRE(objects.size() == 3);
    CHECK(objects[0] == Placed{2000, 110, 30});
    CHECK(objects[1] == Placed{2000, 10, 20});
    CHECK(built.state.spawn_keys.entries.size() == 8);
    // Only the third's key is drawn.
    wh::math::Lcg draws = before;
    draws.next();
    CHECK(built.state.transient.placement_random == draws);
}

TEST_CASE("placed objects stop once only one key per worm is left, and the thinning goes on", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    add_launcher(built);
    built.settings.placed_objects = 1;
    built.settings.spawn_keys_in_order = 1;
    built.settings.placed_mine_fuse = 0;
    built.state.spawn_keys = keys(11);
    seed_spawns(built.state, built.settings);
    // One mine on the last key, then the thinning's turns 1 and 2 drop the
    // first and a drawn one.
    CHECK(placed(built.state) == std::vector<Placed>{{0, 110, 30}});
    CHECK(built.state.spawn_keys.entries.size() == 8);
}

TEST_CASE("drawn keys, and drums or mines by turns as the scheme says", "[placed_objects]") {
    for (const auto& [kind, first, second] :
         {std::tuple{PlacedObjects::DRUMS, true, true}, std::tuple{PlacedObjects::BOTH, true, false},
          std::tuple{PlacedObjects::MINES, false, false}}) {
        INFO("kind " << int{std::to_underlying(kind)});
        setup::BuiltMatch built = eight_worms();
        add_launcher(built);
        built.settings.placed_objects = 2;
        built.settings.placed_object_kind = kind;
        built.settings.placed_mine_fuse = 1;
        built.state.spawn_keys = keys(10);
        seed_spawns(built.state, built.settings);
        const std::vector<Placed> objects = placed(built.state);
        REQUIRE(objects.size() == 2);
        CHECK((objects[0].fuse == -2) == first);
        CHECK((objects[1].fuse == -2) == second);
    }
}

TEST_CASE("a placed mine's fuse left to chance is drawn now, or when it is set off", "[placed_objects]") {
    for (const auto& [late, win, drawn] : {std::tuple{std::uint8_t{1}, WinCondition::LAST_ALLIANCE, false},
                                           std::tuple{std::uint8_t{1}, WinCondition::PLAYERS_VS_COMPUTER, true},
                                           std::tuple{std::uint8_t{0}, WinCondition::LAST_ALLIANCE, true}}) {
        setup::BuiltMatch built = eight_worms();
        add_launcher(built);
        built.settings.placed_objects = 1;
        built.settings.spawn_keys_in_order = 1;
        built.settings.placed_mine_fuse = -1;
        built.settings.late_mine_fuse = late;
        built.settings.win_condition = win;
        built.state.spawn_keys = keys(9);
        wh::math::Lcg random = built.state.transient.placement_random;
        seed_spawns(built.state, built.settings);
        const std::vector<Placed> objects = placed(built.state);
        REQUIRE(objects.size() == 1);
        CHECK(objects[0].fuse == (drawn ? static_cast<std::int32_t>(random.next() % 3000) : -1));
    }
}

TEST_CASE("objects stop taking keys once one per worm is left, whatever the scheme asks", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    add_launcher(built);
    built.settings.placed_objects = 5;
    built.settings.spawn_keys_in_order = 1;
    built.state.spawn_keys = keys(9);
    seed_spawns(built.state, built.settings);
    CHECK(placed(built.state).size() == 1);
    CHECK(built.state.spawn_keys.entries.size() == 8);
}

TEST_CASE("the placing stops when a draw finds no key", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    add_launcher(built);
    built.settings.placed_objects = 4;
    // Weights whose running total shifts to 0: no draw finds a key.
    built.state.spawn_keys = keys(12, 0x10000);
    seed_spawns(built.state, built.settings);
    CHECK(placed(built.state).empty());
    // The thinning drops the last and the first, then finds none either.
    CHECK(built.state.spawn_keys.entries.size() == 10);
}

TEST_CASE("with fewer keys than worms the players place the worms, unless that is ruled out", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    built.state.spawn_keys = keys(7);
    seed_spawns(built.state, built.settings);
    CHECK(built.state.setup.worm_placement == PlacementRule::BY_HAND);
    CHECK(built.state.spawn_keys == keys(7));

    built.state.setup.worm_placement = PlacementRule::SPAWN_KEYS_ONLY;
    seed_spawns(built.state, built.settings);
    CHECK(built.state.setup.worm_placement == PlacementRule::SPAWN_KEYS_ONLY);
}

TEST_CASE("the keys are thinned to one per worm: the last, the first, then three drawn", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    built.state.spawn_keys = keys(10);
    const wh::math::Lcg before = built.state.transient.placement_random;
    seed_spawns(built.state, built.settings);
    // Turn 0 drops key 9, turn 1 key 0; no draw.
    CHECK(built.state.spawn_keys.entries.size() == 8);
    CHECK(built.state.spawn_keys.entries.front().key == keys(10).entries[1].key);
    CHECK(built.state.spawn_keys.entries.back().key == keys(10).entries[8].key);
    CHECK(built.state.transient.placement_random == before);
    CHECK(built.state.setup.worm_placement == PlacementRule::SPAWN_KEYS);
}

TEST_CASE("the thinning stops when a draw finds no key", "[placed_objects]") {
    setup::BuiltMatch built = eight_worms();
    // Weights whose running total shifts to 0: no draw finds a key.
    built.state.spawn_keys = keys(12, 0x10000);
    seed_spawns(built.state, built.settings);
    CHECK(built.state.spawn_keys.entries.size() == 10);
}
