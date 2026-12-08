// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/focus/focus_stack.hh>

namespace wh::controls {

// The free handles 0..15.
FocusStack::FocusStack() {
    for (std::size_t index = 0; index < CAPACITY; ++index) {
        free_[index] = static_cast<std::int16_t>(index);
    }
}

FocusHandle FocusStack::acquire(std::int16_t priority) {
    if (free_count_ == 0) {
        return {};
    }

    const std::int16_t handle = free_[--free_count_];
    std::size_t position = 0;
    while (position < used_count_ && priorities_[position] > priority) {
        ++position;
    }

    for (std::size_t index = used_count_; index > position; --index) {
        priorities_[index] = priorities_[index - 1];
        holders_[index] = holders_[index - 1];
    }

    priorities_[position] = priority;
    holders_[position] = handle;
    ++used_count_;
    return FocusHandle::of(handle);
}

void FocusStack::release(FocusHandle& handle) {
    const std::int32_t found = position(handle);
    if (found < 0) {
        return;
    }

    free_[free_count_++] = static_cast<std::int16_t>(handle.value());

    for (auto index = static_cast<std::size_t>(found); index + 1 < used_count_; ++index) {
        priorities_[index] = priorities_[index + 1];
        holders_[index] = holders_[index + 1];
    }

    --used_count_;
    handle = {};
}

std::int32_t FocusStack::position(FocusHandle handle) const {
    for (std::size_t index = 0; index < used_count_; ++index) {
        if (holders_[index] == handle.value()) {
            return static_cast<std::int32_t>(index);
        }
    }

    return -1;
}

}  // namespace wh::controls
