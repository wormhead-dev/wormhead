// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/stage/object_tree.hh>

#include <catch2/catch_test_macros.hpp>

#include <stdexcept>
#include <string>
#include <utility>
#include <variant>
#include <vector>

using wh::sim::NO_OBJECT;
using wh::sim::ObjectId;
using Tree = wh::sim::ObjectTree<std::string>;

TEST_CASE("an empty tree has no root", "[object tree]") {
    const Tree tree;
    CHECK(tree.root() == NO_OBJECT);
    CHECK(tree.size() == 0);
}

TEST_CASE("objects join their owner's children in order", "[object tree]") {
    Tree tree;
    const ObjectId root = tree.add_root("manager");
    const ObjectId team = tree.add(root, "team");
    const ObjectId worm = tree.add(team, "worm");
    const ObjectId other = tree.add(root, "listener");
    CHECK(tree.root() == root);
    CHECK(tree.size() == 4);
    const auto* const root_node = tree.find(root);
    REQUIRE(root_node != nullptr);
    CHECK(root_node->children.size() == 2);
    CHECK(root_node->children[0] == team);
    CHECK(root_node->children[1] == other);
    CHECK(tree.at(worm).owner == team);
    CHECK(tree.at(worm).kind == "worm");
    // Ids grow with every object.
    CHECK(team < worm);
    CHECK(worm < other);
}

TEST_CASE("removing an object takes everything below it out and empties its slot", "[object tree]") {
    Tree tree;
    const ObjectId root = tree.add_root("manager");
    const ObjectId team = tree.add(root, "team");
    const ObjectId first = tree.add(team, "worm");
    const ObjectId second = tree.add(team, "worm");
    const ObjectId other = tree.add(root, "listener");
    // An already emptied slot below the removed object is passed over.
    tree.remove(first);
    tree.remove(team);
    CHECK(tree.at(team).removed);
    CHECK(tree.at(second).removed);
    CHECK_FALSE(tree.at(other).removed);
    CHECK(tree.at(root).children[0] == NO_OBJECT);
    CHECK(tree.at(root).children.dirty());
    // Removing again, or something that never existed, changes nothing.
    tree.remove(team);
    tree.remove(ObjectId{99});

    tree.sweep();
    CHECK(tree.size() == 2);
    CHECK(tree.find(team) == nullptr);
    CHECK(tree.find(other) != nullptr);
    CHECK(tree.find(ObjectId{99}) == nullptr);
}

TEST_CASE("removing the root takes the whole tree out", "[object tree]") {
    Tree tree;
    const ObjectId root = tree.add_root("manager");
    tree.add(root, "team");
    tree.remove(root);
    tree.sweep();
    CHECK(tree.size() == 0);
}

TEST_CASE("a tree is a value: a copy is independent", "[object tree]") {
    Tree tree;
    const ObjectId root = tree.add_root("manager");
    Tree copy = tree;
    copy.add(root, "team");
    CHECK(tree.size() == 1);
    CHECK(copy.size() == 2);
    const Tree& view = copy;
    CHECK(view.at(root).children.size() == 1);
}

TEST_CASE("at() is an object that must be there, get() its kind", "[object tree]") {
    wh::sim::ObjectTree<std::variant<int, std::string>> tree;
    const ObjectId root = tree.add_root(7);
    const ObjectId named = tree.add(root, std::string("worm"));
    CHECK(tree.at(named).owner == root);
    CHECK(tree.get<int>(root) == 7);
    tree.get<std::string>(named) += 's';
    CHECK(std::as_const(tree).get<std::string>(named) == "worms");
    // As std::map::at and std::get: a missing object or another kind throws.
    CHECK_THROWS_AS(tree.at(ObjectId{named.value + 1}), std::out_of_range);
    CHECK_THROWS_AS(tree.get<int>(named), std::bad_variant_access);
}

TEST_CASE("a visit meets every object once, an owner before what it owns", "[object tree]") {
    Tree tree;
    std::string met;
    const auto meet = [&](ObjectId id) { met += tree.at(id).kind; };
    tree.visit(meet);
    CHECK(met.empty());

    const ObjectId root = tree.add_root("a");
    const ObjectId team = tree.add(root, "b");
    const ObjectId gone = tree.add(team, "x");
    tree.add(team, "c");
    tree.add(root, "d");
    tree.remove(gone);
    tree.visit(meet);
    CHECK(met == "abcd");
}
