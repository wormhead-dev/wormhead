// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/sim/stage/slot_list.hh>

#include <catch2/catch_test_macros.hpp>

#include <vector>

using wh::sim::NO_OBJECT;
using wh::sim::ObjectId;
using wh::sim::SlotList;

namespace {

SlotList list_of(std::initializer_list<std::uint32_t> ids) {
    SlotList list;

    for (const std::uint32_t id : ids) {
        list.append(ObjectId{id});
    }

    return list;
}

std::vector<ObjectId> slots_of(const SlotList& list) { return {list.slots().begin(), list.slots().end()}; }

}  // namespace

TEST_CASE("objects are appended in order", "[slot list]") {
    const SlotList list = list_of({4, 2, 9});
    CHECK(list.size() == 3);
    CHECK(list[0] == ObjectId{4});
    CHECK(list[2] == ObjectId{9});
    CHECK_FALSE(list.dirty());
}

TEST_CASE("an object leaves by having its slot emptied", "[slot list]") {
    SlotList list = list_of({4, 2, 9});
    CHECK(list.empty_slot(ObjectId{2}));
    CHECK(slots_of(list) == std::vector{ObjectId{4}, NO_OBJECT, ObjectId{9}});
    CHECK(list.dirty());
    // An index still counts the empty slot.
    CHECK(list.index_of(ObjectId{9}) == 2u);
    CHECK_FALSE(list.index_of(ObjectId{2}).has_value());
}

TEST_CASE("emptying an object that is not in the list changes nothing", "[slot list]") {
    SlotList list = list_of({4});
    CHECK_FALSE(list.empty_slot(ObjectId{5}));
    CHECK_FALSE(list.dirty());
}

TEST_CASE("compacting squeezes out the empty slots and keeps the order", "[slot list]") {
    SlotList list = list_of({1, 2, 3, 4});
    list.empty_slot(ObjectId{1});
    list.empty_slot(ObjectId{3});
    list.compact();
    CHECK(slots_of(list) == std::vector{ObjectId{2}, ObjectId{4}});
    CHECK_FALSE(list.dirty());
    CHECK(list.index_of(ObjectId{4}) == 1u);
}

TEST_CASE("compacting a clean list changes nothing", "[slot list]") {
    SlotList list = list_of({1, 2});
    list.compact();
    CHECK(slots_of(list) == std::vector{ObjectId{1}, ObjectId{2}});
}

TEST_CASE("placing an object at a saved index fills the gap with empty slots", "[slot list]") {
    SlotList list = list_of({1});
    CHECK(list.place_at(3, ObjectId{4}));
    CHECK(slots_of(list) == std::vector{ObjectId{1}, NO_OBJECT, NO_OBJECT, ObjectId{4}});
    // A reload does not mark the list dirty, so its gaps stay until something leaves.
    CHECK_FALSE(list.dirty());
    CHECK(list.place_at(1, ObjectId{2}));
    // An occupied slot is left alone.
    CHECK_FALSE(list.place_at(1, ObjectId{3}));
    CHECK(list[1] == ObjectId{2});
}
