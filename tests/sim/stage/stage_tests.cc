// SPDX-License-Identifier: GPL-3.0-or-later
// The order of work the stage gives, with small test kinds that write down
// what they hear: depth first through the tree, each handler choosing when its
// children hear a message, and every effect immediate.
#include <stage/stage.hh>

#include <catch2/catch_test_macros.hpp>

#include <format>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace test {
namespace {

using wh::sim::ObjectId;

struct Ping {
    int value;
};

using Message = std::variant<Ping>;

struct Log {
    std::vector<std::string> lines;
    int leaves_heard = 0;
};

// Passes every message on first, then reports how many leaves heard it.
struct Root {};

// Says it heard a message, then (unless told otherwise) passes it on.
struct Group {
    char name;
    bool passes_on = true;
    bool leaves_first = false;
    bool adds_child = false;
};

enum class Reaction {
    LISTEN,
    ADD_SIBLING,
    REMOVE_NEXT,
    CALL_ROOT
};

struct Leaf {
    char name;
    Reaction reaction = Reaction::LISTEN;
    ObjectId next{};
};

int value_of(const Message& message) { return std::get<Ping>(message).value; }

// Writes down every delivery the stage tells it of.
struct Listener {
    std::vector<std::pair<ObjectId, int>> heard;

    void delivered(ObjectId target, const Message& message) noexcept { heard.emplace_back(target, value_of(message)); }

    void on_event(int event) noexcept { told.push_back(event); }

    std::vector<int> told;
};

using Kind = std::variant<Root, Group, Leaf>;
using Delivery = wh::sim::Delivery<Kind, Message, Log, Listener>;
using Stage = wh::sim::Stage<Kind, Message, Log, Listener>;
using Tree = wh::sim::ObjectTree<Kind>;

void receive(Root&, const Message& message, Delivery& delivery) {
    delivery.forward(message);
    delivery.context().lines.push_back(
        std::format("root after {}: {} heard", value_of(message), delivery.context().leaves_heard));
}

void receive(Group& group, const Message& message, Delivery& delivery) {
    delivery.context().lines.push_back(std::format("group {} hears {}", group.name, value_of(message)));

    if (group.adds_child) {
        delivery.spawn(Leaf{.name = 'c'});
    }

    if (group.leaves_first) {
        delivery.remove_self();
    }

    if (group.passes_on) {
        delivery.forward(message);
    }
}

void receive(Leaf& leaf, const Message& message, Delivery& delivery) {
    Log& log = delivery.context();
    log.lines.push_back(std::format("leaf {} hears {}", leaf.name, value_of(message)));
    ++log.leaves_heard;
    auto& objects = delivery.objects();

    switch (leaf.reaction) {
    case Reaction::LISTEN:
        break;
    case Reaction::ADD_SIBLING:
        objects.add(objects.at(delivery.self()).owner, Leaf{.name = 'n'});
        leaf.reaction = Reaction::LISTEN;
        break;
    case Reaction::REMOVE_NEXT:
        objects.remove(leaf.next);
        break;
    case Reaction::CALL_ROOT:
        leaf.reaction = Reaction::LISTEN;
        delivery.send(objects.root(), Ping{value_of(message) + 1});
        log.lines.push_back(std::format("leaf {} carries on", leaf.name));
        break;
    }
}

static_assert(wh::sim::ALL_OBJECT_KINDS<Kind, Message, Log, Listener>);

struct Match {
    Tree objects;
    Log log;
    ObjectId root = objects.add_root(Root{});

    void deliver(ObjectId target, int value) {
        Stage stage(objects, log);
        stage.deliver(target, Ping{value});
    }
};

}  // namespace
}  // namespace test

using test::Group;
using test::Leaf;
using test::Reaction;
using Lines = std::vector<std::string>;

TEST_CASE("a message passes down the tree depth first, in the children's order", "[stage]") {
    test::Match match;
    const auto a = match.objects.add(match.root, Group{.name = 'A'});
    match.objects.add(a, Leaf{.name = '1'});
    match.objects.add(a, Leaf{.name = '2'});
    const auto b = match.objects.add(match.root, Group{.name = 'B'});
    match.objects.add(b, Leaf{.name = '3'});
    match.deliver(match.root, 1);
    // The root's work after passing the message on sees what everything below did.
    CHECK(match.log.lines == Lines{"group A hears 1", "leaf 1 hears 1", "leaf 2 hears 1", "group B hears 1",
                                   "leaf 3 hears 1", "root after 1: 3 heard"});
}

TEST_CASE("an object added while its owner passes a message on hears it too", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G'});
    match.objects.add(group, Leaf{.name = 'a', .reaction = Reaction::ADD_SIBLING});
    match.objects.add(group, Leaf{.name = 'b'});
    match.deliver(group, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "leaf a hears 1", "leaf b hears 1", "leaf n hears 1"});
}

TEST_CASE("a handler can add a child of its own before passing the message on", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G', .adds_child = true});
    match.objects.add(group, Leaf{.name = 'a'});
    match.deliver(group, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "leaf a hears 1", "leaf c hears 1"});
    CHECK(match.objects.at(group).children.size() == 2);
}

TEST_CASE("an object removed during a pass hears nothing, and the rest still do", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G'});
    const auto first = match.objects.add(group, Leaf{.name = 'a', .reaction = Reaction::REMOVE_NEXT});
    const auto second = match.objects.add(group, Leaf{.name = 'b'});
    match.objects.add(group, Leaf{.name = 'c'});
    match.objects.get<Leaf>(first).next = second;
    match.deliver(group, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "leaf a hears 1", "leaf c hears 1"});
}

TEST_CASE("an object that removes itself takes its children out of the pass", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G', .leaves_first = true});
    match.objects.add(group, Leaf{.name = 'a'});
    match.deliver(match.root, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "root after 1: 0 heard"});
}

TEST_CASE("an object that does not pass a message on keeps it from its children", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G', .passes_on = false});
    match.objects.add(group, Leaf{.name = 'a'});
    match.deliver(match.root, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "root after 1: 0 heard"});
}

TEST_CASE("a message sent while another is handled is handled at once", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G'});
    match.objects.add(group, Leaf{.name = 'a', .reaction = Reaction::CALL_ROOT});
    match.objects.add(group, Leaf{.name = 'b'});
    match.deliver(match.root, 1);
    CHECK(match.log.lines == Lines{"group G hears 1", "leaf a hears 1",
                                   // the whole tree hears 2 before leaf a carries on
                                   "group G hears 2", "leaf a hears 2", "leaf b hears 2", "root after 2: 3 heard",
                                   "leaf a carries on", "leaf b hears 1", "root after 1: 4 heard"});
}

TEST_CASE("an observer hears every delivery in order, and none to a removed object", "[stage]") {
    test::Match match;
    const auto group = match.objects.add(match.root, Group{.name = 'G'});
    const auto kept = match.objects.add(group, Leaf{.name = 'a'});
    const auto removed = match.objects.add(group, Leaf{.name = 'b'});
    match.objects.remove(removed);
    test::Listener listener;
    test::Stage stage(match.objects, match.log, &listener);
    stage.deliver(match.root, test::Ping{7});
    stage.deliver(removed, test::Ping{8});
    using Heard = std::vector<std::pair<wh::sim::ObjectId, int>>;
    CHECK(listener.heard == Heard{{match.root, 7}, {group, 7}, {kept, 7}});
}

TEST_CASE("an event goes to the observer, if the stage has one", "[stage]") {
    test::Match match;
    test::Listener listener;
    const auto tell = [](auto&, test::Delivery& delivery) { delivery.emit(7); };
    test::Stage(match.objects, match.log).call(match.root, tell);
    test::Stage(match.objects, match.log, &listener).call(match.root, tell);
    CHECK(listener.told == std::vector<int>{7});
}

TEST_CASE("a removed or unknown object hears nothing", "[stage]") {
    test::Match match;
    const auto leaf = match.objects.add(match.root, Leaf{.name = 'a'});
    match.objects.remove(leaf);
    match.deliver(leaf, 1);
    match.deliver(wh::sim::ObjectId{99}, 1);
    CHECK(match.log.lines.empty());
}

TEST_CASE("a call runs on a live object only", "[stage]") {
    test::Match match;
    const auto kept = match.objects.add(match.root, Leaf{.name = 'k'});
    const auto removed = match.objects.add(match.root, Leaf{.name = 'r'});
    match.objects.remove(removed);
    std::vector<wh::sim::ObjectId> reached;
    const auto note = [&](auto&, test::Delivery& delivery) { reached.push_back(delivery.self()); };
    test::Stage stage(match.objects, match.log);

    for (const wh::sim::ObjectId target : {removed, wh::sim::ObjectId{99}, kept}) {
        stage.call(target, note);
    }

    CHECK(reached == std::vector<wh::sim::ObjectId>{kept});
}
