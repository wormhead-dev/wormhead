// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/focus/focus_stack.hh>

#include <catch2/catch_test_macros.hpp>

#include <cstddef>
#include <cstdint>
#include <vector>

using namespace wh::controls;

TEST_CASE("a handle is none until a stack gives it") {
    const FocusHandle none;
    CHECK_FALSE(none.held());
    CHECK(none.value() == -1);
    CHECK(FocusHandle::of(3).held());
    CHECK(FocusHandle::of(3).value() == 3);
}

TEST_CASE("handles come from the top of the free list, 15 first") {
    FocusStack stack;
    CHECK(stack.acquire(2) == FocusHandle::of(15));
    CHECK(stack.acquire(2) == FocusHandle::of(14));
    CHECK(stack.size() == 2);
}

TEST_CASE("a higher priority goes on top, an equal one before the earlier") {
    FocusStack stack;
    const FocusHandle manager = stack.acquire(1);
    const FocusHandle team = stack.acquire(2);
    CHECK(stack.on_top(team));
    CHECK(stack.position(manager) == 1);
    const FocusHandle menu = stack.acquire(6);
    CHECK(stack.on_top(menu));
    CHECK(stack.position(team) == 1);
    const FocusHandle second_team = stack.acquire(2);
    CHECK(stack.position(second_team) == 1);
    CHECK(stack.position(team) == 2);
    CHECK(stack.position(manager) == 3);
    const FocusHandle low = stack.acquire(0);
    CHECK(stack.position(low) == 4);
    const std::vector<std::int16_t> holders(stack.holders().begin(), stack.holders().end());
    CHECK(holders == std::vector<std::int16_t>{
                         static_cast<std::int16_t>(menu.value()), static_cast<std::int16_t>(second_team.value()),
                         static_cast<std::int16_t>(team.value()), static_cast<std::int16_t>(manager.value()),
                         static_cast<std::int16_t>(low.value())});
}

TEST_CASE("a released place leaves the stack and its handle becomes none") {
    FocusStack stack;
    FocusHandle manager = stack.acquire(1);
    FocusHandle team = stack.acquire(2);
    stack.release(team);
    CHECK_FALSE(team.held());
    CHECK(stack.on_top(manager));
    CHECK(stack.position(FocusHandle::of(14)) == -1);
    // A handle the stack does not hold is left as it is.
    FocusHandle stranger = FocusHandle::of(9);
    stack.release(stranger);
    CHECK(stranger == FocusHandle::of(9));
    FocusHandle none;
    stack.release(none);
    CHECK_FALSE(none.held());
    // The released handle is the next given.
    CHECK(stack.acquire(5) == FocusHandle::of(14));
    stack.release(manager);
    CHECK(stack.size() == 1);
}

TEST_CASE("a full stack gives no handle") {
    FocusStack stack;
    std::vector<FocusHandle> held;
    held.reserve(FocusStack::CAPACITY);

    for (std::size_t index = 0; index < FocusStack::CAPACITY; ++index) {
        held.push_back(stack.acquire(1));
    }

    CHECK_FALSE(stack.acquire(1).held());
    stack.release(held.front());
    CHECK(stack.acquire(1).held());
}

TEST_CASE("an empty stack holds nothing") {
    const FocusStack stack;
    CHECK(stack.position(FocusHandle::of(15)) == -1);
    CHECK_FALSE(stack.on_top(FocusHandle{}));
    CHECK(stack == FocusStack{});
}
