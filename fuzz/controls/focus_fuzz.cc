// SPDX-License-Identifier: GPL-3.0-or-later
// libFuzzer target for the focus stacks. The input is a run of operations, an
// opcode byte and its operand: acquire at any priority, release any handle
// (held, released or never given), ask any handle's position. Invariants:
// the stack gives a handle only while it has room and never one it holds;
// the holders stay in order of priority, highest first, each once; a handle
// it holds has a position, and a released one is none and has none.
#include <wh/controls/focus/focus_stack.hh>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <span>

namespace {

using wh::controls::FocusHandle;
using wh::controls::FocusStack;

constexpr std::int32_t NOT_HELD = -0x10000;

void require(bool condition) {
    if (!condition) {
        std::terminate();
    }
}

// A handle number from -1 (none) to 15.
std::int16_t handle_number(std::uint8_t operand) {
    return static_cast<std::int16_t>(static_cast<int>(operand % (FocusStack::CAPACITY + 1)) - 1);
}

}  // namespace

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size);

extern "C" int LLVMFuzzerTestOneInput(const std::uint8_t* data, std::size_t size) {
    const std::span<const std::uint8_t> bytes(data, size);
    FocusStack stack;
    // Each handle's priority while the stack holds it.
    std::array<std::int32_t, FocusStack::CAPACITY> priority_of{};
    priority_of.fill(NOT_HELD);
    const auto holds = [&priority_of](std::int16_t number) {
        return number >= 0 && priority_of[static_cast<std::size_t>(number)] != NOT_HELD;
    };

    for (std::size_t index = 0; index + 1 < bytes.size(); index += 2) {
        const std::uint8_t opcode = bytes[index];
        const std::uint8_t operand = bytes[index + 1];
        if (opcode % 3 == 0) {
            const auto priority = static_cast<std::int16_t>(static_cast<std::int8_t>(operand));
            const bool room = stack.size() < FocusStack::CAPACITY;
            const FocusHandle handle = stack.acquire(priority);
            require(handle.held() == room);

            if (handle.held()) {
                require(!holds(static_cast<std::int16_t>(handle.value())));
                priority_of[static_cast<std::size_t>(handle.value())] = priority;
            }
        } else if (opcode % 3 == 1) {
            const std::int16_t number = handle_number(operand);
            const bool held = holds(number);
            FocusHandle handle = FocusHandle::of(number);
            stack.release(handle);
            require(handle.held() == (number >= 0 && !held));

            if (held) {
                priority_of[static_cast<std::size_t>(number)] = NOT_HELD;
            }
        } else {
            const std::int16_t number = handle_number(operand);
            require((stack.position(FocusHandle::of(number)) >= 0) == holds(number));
        }

        // The holders in order, highest priority first, each once.
        std::int32_t previous = 0x10000;

        for (std::int32_t position = 0; position < static_cast<std::int32_t>(stack.size()); ++position) {
            std::size_t found = FocusStack::CAPACITY;

            for (std::size_t number = 0; number < FocusStack::CAPACITY; ++number) {
                if (stack.position(FocusHandle::of(static_cast<std::int16_t>(number))) == position) {
                    found = number;
                }
            }

            require(found < FocusStack::CAPACITY);
            require(priority_of[found] != NOT_HELD && priority_of[found] <= previous);
            previous = priority_of[found];
        }
    }

    return 0;
}
