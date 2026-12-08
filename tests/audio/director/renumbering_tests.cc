// SPDX-License-Identifier: GPL-3.0-or-later
// wh::audio::renumbering: the same objects under new numbers.
#include <wh/audio/director/renumbering.hh>
#include <wh/sim/state/match_state.hh>

#include <catch2/catch_test_macros.hpp>

#include <map>
#include <optional>
#include <vector>

using wh::audio::objects_in_order;
using wh::audio::OrderedObject;
using wh::audio::renumbering;
using wh::sim::ObjectId;

namespace {

// A manager owning two teams, each owning a worm; the first team's worm
// is added last, so creation order is not the order of work.
struct Built {
    wh::sim::MatchState match{};
    ObjectId root{};
    ObjectId first_team{};
    ObjectId second_team{};
    ObjectId first_worm{};
    ObjectId second_worm{};
};

Built build() {
    Built built;
    built.root = built.match.objects.add_root(wh::sim::Manager{});
    built.first_team = built.match.objects.add(built.root, wh::sim::Team{});
    built.second_team = built.match.objects.add(built.root, wh::sim::Team{});
    built.second_worm = built.match.objects.add(built.second_team, wh::sim::Worm{});
    built.first_worm = built.match.objects.add(built.first_team, wh::sim::Worm{});
    return built;
}

}  // namespace

TEST_CASE("the objects come each owner before its children, in their slots", "[renumbering]") {
    const Built built = build();
    const std::vector<OrderedObject> order = objects_in_order(built.match);
    REQUIRE(order.size() == 5);
    CHECK(order[0].id == built.root);
    CHECK(order[1].id == built.first_team);
    CHECK(order[2].id == built.first_worm);
    CHECK(order[3].id == built.second_team);
    CHECK(order[4].id == built.second_worm);
    CHECK(order[2].kind == order[4].kind);
    CHECK(order[1].kind != order[2].kind);
}

TEST_CASE("removed objects and emptied slots are passed over", "[renumbering]") {
    Built built = build();
    built.match.objects.remove(built.first_team);
    const std::vector<OrderedObject> order = objects_in_order(built.match);
    REQUIRE(order.size() == 3);
    CHECK(order[1].id == built.second_team);
    CHECK(order[2].id == built.second_worm);
    CHECK(objects_in_order(wh::sim::MatchState{}).empty());
    built.match.objects.remove(built.root);
    CHECK(objects_in_order(built.match).empty());
}

TEST_CASE("the same tree numbered anew maps each object to its counterpart", "[renumbering]") {
    const Built before = build();
    // The same objects, numbered in their order of work.
    wh::sim::MatchState after{};
    const ObjectId root = after.objects.add_root(wh::sim::Manager{});
    const ObjectId first_team = after.objects.add(root, wh::sim::Team{});
    const ObjectId first_worm = after.objects.add(first_team, wh::sim::Worm{});
    const ObjectId second_team = after.objects.add(root, wh::sim::Team{});
    const ObjectId second_worm = after.objects.add(second_team, wh::sim::Worm{});
    const auto ids = renumbering(before.match, after);
    REQUIRE(ids.has_value());
    CHECK(ids.value() == std::map<ObjectId, ObjectId>{{before.root, root},
                                                      {before.first_team, first_team},
                                                      {before.first_worm, first_worm},
                                                      {before.second_team, second_team},
                                                      {before.second_worm, second_worm}});
}

TEST_CASE("trees of another shape are not matched", "[renumbering]") {
    const Built before = build();
    Built fewer = build();
    fewer.match.objects.remove(fewer.second_worm);
    CHECK_FALSE(renumbering(before.match, fewer.match).has_value());
    // The same count, another kind in a place.
    wh::sim::MatchState other{};
    const ObjectId root = other.objects.add_root(wh::sim::Manager{});
    const ObjectId team = other.objects.add(root, wh::sim::Team{});
    other.objects.add(team, wh::sim::Worm{});
    const ObjectId second = other.objects.add(root, wh::sim::Team{});
    other.objects.add(second, wh::sim::Team{});
    CHECK_FALSE(renumbering(before.match, other).has_value());
}
