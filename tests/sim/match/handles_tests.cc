// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/handles.hh>

#include <support/match_checks.hh>

#include <catch2/catch_test_macros.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>

using namespace wh::sim;
using wh::sim::testing::noted;

namespace {

MatchState with_free_slots(std::initializer_list<std::uint32_t> slots) {
    MatchState state{};
    HandleRegistry& registry = state.data.handles;
    registry.capacity = HANDLE_SLOTS;

    for (const std::uint32_t slot : slots) {
        registry.free_slots[registry.free_slot_count++] = slot;
    }

    return state;
}

// Entities in slots 3, 5 and 7, made in that order: each constructor takes
// its handle and touches it, so 7 is the newest (age 0) and 3 the oldest.
MatchState with_three_entities() {
    MatchState state = with_free_slots({7, 5, 3});

    for (int entity = 0; entity < 3; ++entity) {
        touch_handle(state, take_handle(state));
    }

    return state;
}

}  // namespace

TEST_CASE("a new entity takes the top free slot as the newest handle", "[handles]") {
    MatchState state = with_free_slots({3, 5});
    HandleRegistry& registry = state.data.handles;
    CHECK(take_handle(state) == 5);
    CHECK(registry.free_slot_count == 1u);
    CHECK(registry.next_handle == 1u);
    CHECK(registry.handle_to_slot[5] == 0u);
    CHECK(registry.slot_to_handle[0] == 5u);
    CHECK(take_handle(state) == 3);
    CHECK(registry.handle_to_slot[3] == 1u);
    CHECK(registry.slot_to_handle[1] == 3u);
    // With the stack empty there is no handle.
    CHECK(take_handle(state) == -1);
    CHECK(state.unported.parts.empty());
}

TEST_CASE("a broken handle registry is reported, not followed", "[handles]") {
    MatchState state = with_free_slots({});
    state.data.handles.free_slot_count = HANDLE_SLOTS + 1;
    CHECK(take_handle(state) == -1);
    REQUIRE(state.unported.parts.size() == 1);
    CHECK(std::string(state.unported.parts[0]) == "an entity-handle index out of range");

    MatchState bad_slot = with_free_slots({static_cast<std::uint32_t>(HANDLE_SLOTS)});
    CHECK(take_handle(bad_slot) == -1);
    CHECK(bad_slot.unported.parts.size() == 1);

    MatchState full = with_free_slots({1});
    full.data.handles.next_handle = HANDLE_SLOTS;
    CHECK(take_handle(full) == -1);
    CHECK(full.unported.parts.size() == 1);
}

TEST_CASE("each new entity's touched slot is the newest, the others one older", "[handles]") {
    const MatchState state = with_three_entities();
    const HandleRegistry& registry = state.data.handles;
    CHECK(registry.next_handle == 3u);
    CHECK(registry.slot_to_handle[0] == 3u);
    CHECK(registry.slot_to_handle[1] == 5u);
    CHECK(registry.slot_to_handle[2] == 7u);
    CHECK(registry.handle_to_slot[7] == 0u);
    CHECK(registry.handle_to_slot[5] == 1u);
    CHECK(registry.handle_to_slot[3] == 2u);
}

TEST_CASE("a touched slot becomes the newest; only the slots younger than it age", "[handles]") {
    MatchState state = with_three_entities();
    const HandleRegistry& registry = state.data.handles;
    touch_handle(state, 5);
    CHECK(registry.handle_to_slot[5] == 0u);
    CHECK(registry.handle_to_slot[7] == 1u);
    CHECK(registry.handle_to_slot[3] == 2u);
    // The newest slot touched again changes nothing.
    touch_handle(state, 5);
    CHECK(registry.handle_to_slot[5] == 0u);
    CHECK(registry.handle_to_slot[7] == 1u);
    CHECK(state.unported.parts.empty());
}

TEST_CASE("touching no slot ages every slot and restarts the count, in a registry of 256", "[handles]") {
    MatchState large = with_three_entities();
    const HandleRegistry before = large.data.handles;
    touch_handle(large, -1);
    CHECK(large.data.handles.next_handle == before.next_handle);
    CHECK(large.data.handles.handle_to_slot == before.handle_to_slot);

    MatchState small = with_three_entities();
    HandleRegistry& registry = small.data.handles;
    registry.capacity = 0x100;
    touch_handle(small, -1);
    CHECK(registry.next_handle == 0u);
    CHECK(registry.handle_to_slot[7] == 1u);
    CHECK(registry.handle_to_slot[5] == 2u);
    CHECK(registry.handle_to_slot[3] == 3u);
    // With the count restarted there is nothing left to age.
    touch_handle(small, -1);
    CHECK(registry.handle_to_slot[3] == 3u);
}

TEST_CASE("a released slot goes back on the free stack and the older slots grow one younger", "[handles]") {
    MatchState state = with_three_entities();
    const HandleRegistry& registry = state.data.handles;
    release_handle(state, 5);
    CHECK(registry.free_slot_count == 1u);
    CHECK(registry.free_slots[0] == 5u);
    // The newest handle fills the released one's place.
    CHECK(registry.next_handle == 2u);
    CHECK(registry.slot_to_handle[0] == 3u);
    CHECK(registry.slot_to_handle[1] == 7u);
    CHECK(registry.handle_to_slot[5] == 0xFFFFFFFFu);
    CHECK(registry.handle_to_slot[3] == 1u);
    CHECK(registry.handle_to_slot[7] == 0u);
    // The slot is the next one taken.
    CHECK(take_handle(state) == 5);
    CHECK(state.unported.parts.empty());
}

TEST_CASE("releasing no slot does nothing; a slot not in use still ages the others", "[handles]") {
    MatchState state = with_three_entities();
    const HandleRegistry before = state.data.handles;
    release_handle(state, -1);
    CHECK(state.data.handles.next_handle == before.next_handle);
    CHECK(state.data.handles.handle_to_slot == before.handle_to_slot);
    // Slot 9 was never taken: its age reads 0, so every older slot grows
    // younger, but nothing goes back on the stack.
    release_handle(state, 9);
    const HandleRegistry& registry = state.data.handles;
    CHECK(registry.free_slot_count == 0u);
    CHECK(registry.next_handle == 3u);
    CHECK(registry.handle_to_slot[3] == 1u);
    CHECK(registry.handle_to_slot[5] == 0u);
    CHECK(registry.handle_to_slot[7] == 0u);
}

TEST_CASE("touches and releases outside the registry are reported, not followed", "[handles]") {
    const std::string_view out_of_range = "an entity-handle index out of range";
    const auto slot = static_cast<std::int32_t>(HANDLE_SLOTS);

    MatchState touched = with_three_entities();
    touch_handle(touched, slot);
    CHECK(noted(touched, out_of_range));

    MatchState released = with_three_entities();
    release_handle(released, slot);
    CHECK(noted(released, out_of_range));
    CHECK(released.data.handles.free_slot_count == 0u);

    // A count past the registry's end stops the walk where it leaves the
    // registry; the touch itself still makes the slot the newest.
    MatchState long_touch = with_three_entities();
    long_touch.data.handles.next_handle = HANDLE_SLOTS + 1;
    touch_handle(long_touch, 3);
    CHECK(noted(long_touch, out_of_range));
    CHECK(long_touch.data.handles.handle_to_slot[3] == 0u);
    CHECK(long_touch.data.handles.handle_to_slot[5] == 2u);
    CHECK(long_touch.data.handles.handle_to_slot[7] == 1u);

    MatchState long_release = with_three_entities();
    long_release.data.handles.next_handle = HANDLE_SLOTS + 1;
    release_handle(long_release, 3);
    CHECK(noted(long_release, out_of_range));
    CHECK(long_release.data.handles.free_slot_count == 0u);

    // So does a handle that names a slot past the end, or one before it
    // (read signed, 0xFFFFFFFF is -1), before any slot ages.
    for (const std::uint32_t named : {5000u, 0xFFFFFFFFu}) {
        MatchState bad_touch = with_three_entities();
        bad_touch.data.handles.slot_to_handle[0] = named;
        touch_handle(bad_touch, 3);
        CHECK(noted(bad_touch, out_of_range));
        CHECK(bad_touch.data.handles.handle_to_slot[3] == 0u);
        CHECK(bad_touch.data.handles.handle_to_slot[5] == 1u);
        CHECK(bad_touch.data.handles.handle_to_slot[7] == 0u);

        MatchState bad_release = with_three_entities();
        bad_release.data.handles.slot_to_handle[0] = named;
        release_handle(bad_release, 7);
        CHECK(noted(bad_release, out_of_range));
        CHECK(bad_release.data.handles.free_slot_count == 0u);
        CHECK(bad_release.data.handles.next_handle == 3u);
    }
}

TEST_CASE("a release onto a full free stack is reported and keeps the slot", "[handles]") {
    MatchState state = with_three_entities();
    HandleRegistry& registry = state.data.handles;
    registry.free_slot_count = HANDLE_SLOTS;
    release_handle(state, 5);
    CHECK(noted(state, "an entity-handle stack overflow"));
    CHECK(registry.next_handle == 3u);
    CHECK(registry.slot_to_handle[1] == 5u);
    CHECK(registry.handle_to_slot[5] == 1u);
}
