// SPDX-License-Identifier: GPL-3.0-or-later
#include <match/handles.hh>

#include <cstddef>

namespace wh::sim {

namespace {

bool in_registry(std::int32_t index) { return index >= 0 && static_cast<std::size_t>(index) < HANDLE_SLOTS; }

// The walk makes twice: every slot in use younger than `threshold` ages by
// one. The count is read again on every turn of the loop.
void age_younger(MatchState& match, std::int32_t threshold) {
    HandleRegistry& registry = match.data.handles;
    for (std::int32_t index = 0; index < static_cast<std::int32_t>(registry.next_handle); ++index) {
        if (!in_registry(index)) {
            match.unported.note("an entity-handle index out of range");
            return;
        }

        const auto other = static_cast<std::int32_t>(registry.slot_to_handle[static_cast<std::size_t>(index)]);
        if (!in_registry(other)) {
            match.unported.note("an entity-handle index out of range");
            return;
        }

        auto& age = registry.handle_to_slot[static_cast<std::size_t>(other)];
        if (static_cast<std::int32_t>(age) < threshold) {
            ++age;
        }
    }
}

}  // namespace

void touch_handle(MatchState& match, std::int32_t slot) {
    HandleRegistry& registry = match.data.handles;

    if (slot < 0) {
        if (static_cast<std::int32_t>(registry.capacity) > 0x100) {
            return;
        }

        const auto count = static_cast<std::int32_t>(registry.next_handle);
        if (count == 0) {
            return;
        }

        age_younger(match, count);
        registry.next_handle = 0;
        return;
    }

    if (!in_registry(slot)) {
        match.unported.note("an entity-handle index out of range");
        return;
    }

    const auto threshold = static_cast<std::int32_t>(registry.handle_to_slot[static_cast<std::size_t>(slot)]);
    if (threshold == 0) {
        return;
    }

    age_younger(match, threshold);
    registry.handle_to_slot[static_cast<std::size_t>(slot)] = 0;
}

void release_handle(MatchState& match, std::int32_t slot) {
    if (slot < 0) {
        return;
    }

    HandleRegistry& registry = match.data.handles;

    if (!in_registry(slot)) {
        match.unported.note("an entity-handle index out of range");
        return;
    }

    const auto age = static_cast<std::int32_t>(registry.handle_to_slot[static_cast<std::size_t>(slot)]);
    const auto count = static_cast<std::int32_t>(registry.next_handle);
    for (std::int32_t index = 0; index < count; ++index) {
        if (!in_registry(index)) {
            match.unported.note("an entity-handle index out of range");
            return;
        }

        const auto other = static_cast<std::int32_t>(registry.slot_to_handle[static_cast<std::size_t>(index)]);
        if (!in_registry(other)) {
            match.unported.note("an entity-handle index out of range");
            return;
        }

        auto& other_age = registry.handle_to_slot[static_cast<std::size_t>(other)];
        if (static_cast<std::int32_t>(other_age) > age) {
            --other_age;
        }
    }

    for (std::int32_t index = 0; index < count; ++index) {
        auto& held = registry.slot_to_handle[static_cast<std::size_t>(index)];
        if (held != static_cast<std::uint32_t>(slot)) {
            continue;
        }

        if (registry.free_slot_count >= HANDLE_SLOTS) {
            match.unported.note("an entity-handle stack overflow");
            return;
        }

        registry.free_slots[registry.free_slot_count++] = held;
        held = registry.slot_to_handle[--registry.next_handle];
        registry.handle_to_slot[static_cast<std::size_t>(slot)] = 0xFFFFFFFFu;
        return;
    }
}

std::int32_t take_handle(MatchState& match) {
    HandleRegistry& registry = match.data.handles;
    if (registry.free_slot_count == 0) {
        return -1;
    }

    if (registry.free_slot_count > HANDLE_SLOTS) {
        match.unported.note("an entity-handle index out of range");
        return -1;
    }

    const std::uint32_t slot = registry.free_slots[--registry.free_slot_count];
    const std::uint32_t handle = registry.next_handle;
    if (slot >= HANDLE_SLOTS || handle >= HANDLE_SLOTS) {
        match.unported.note("an entity-handle index out of range");
        return -1;
    }

    registry.handle_to_slot[slot] = handle;
    registry.slot_to_handle[handle] = slot;
    ++registry.next_handle;
    return static_cast<std::int32_t>(slot);
}

}  // namespace wh::sim
