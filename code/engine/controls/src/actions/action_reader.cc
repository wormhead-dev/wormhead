// SPDX-License-Identifier: GPL-3.0-or-later
#include <wh/controls/actions/action_reader.hh>

#include <algorithm>
#include <utility>

namespace wh::controls {

namespace {

[[nodiscard]] Latch latch_for(Query query) {
    // WA.exe stores the query's mode as the latch, so HELD stores none.
    return static_cast<Latch>(std::to_underlying(query));
}

[[nodiscard]] bool fits(Modifier rule, bool down) {
    if (rule == Modifier::UP) {
        return !down;
    }

    if (rule == Modifier::DOWN) {
        return down;
    }

    return true;
}

}  // namespace

ActionReader::ActionReader(EdgeModel model, BindingSet bindings, ContextStack contexts)
    : model_(model)
    , bindings_(std::move(bindings))
    , contexts_(std::move(contexts)) {
    reset_edges();
}

void ActionReader::set_bindings(BindingSet bindings) {
    bindings_ = std::move(bindings);
    reset_edges();
}

void ActionReader::reset_edges() {
    for (std::size_t action = 0; action < ACTION_COUNT; ++action) {
        seen_[action].assign(bindings_.triggers(static_cast<Action>(action)).size(), Seen{});
    }
}

bool ActionReader::locked(Action action) const {
    const auto index = std::to_underlying(action);
    return index < ACTION_COUNT && locks_.test(index);
}

bool ActionReader::physical_held(const Devices& devices, Action action) const {
    if (std::to_underlying(action) >= ACTION_COUNT) {
        return false;
    }

    if (rule_of(action) != ActionRule::FIRST_TRIGGER) {
        ActionReader copy = *this;
        Devices copy_devices = devices;
        return copy.held(copy_devices, action);
    }

    for (const Trigger& trigger : bindings_.triggers(action)) {
        if (!usable(devices, action, trigger)) {
            continue;
        }

        if (model_ == EdgeModel::WA ? devices.slot_down(trigger.control) : devices.down(trigger.control)) {
            return true;
        }
    }

    return false;
}

bool ActionReader::query(Devices& devices, Action action, Query query) {
    if (std::to_underlying(action) >= ACTION_COUNT) {
        return false;
    }

    switch (rule_of(action)) {
    case ActionRule::CONTROL_LOCKS:
        return control_locks(devices, action, query);
    case ActionRule::RELEASE_KEYS:
        return release_keys(devices, action, query);
    case ActionRule::LOCK_LIGHT:
        return lock_light(devices, action);
    default:  // FIRST_TRIGGER
        return first_trigger(devices, action, query);
    }
}

// Shift, Ctrl or Alt: WA.exe reads its own table's shared slot, the other model
// either key.
bool ActionReader::modifier_down(const Devices& devices, Key left) const {
    if (model_ == EdgeModel::WA) {
        return devices.slot_down(left);
    }

    if (left == Key::LEFT_SHIFT) {
        return devices.shift();
    }

    return left == Key::LEFT_CTRL ? devices.ctrl() : devices.alt();
}

bool ActionReader::control_taken(const Devices& devices, Action action) const {
    if (std::to_underlying(action) >= ACTION_COUNT || rule_of(action) != ActionRule::FIRST_TRIGGER) {
        return false;
    }

    return std::ranges::any_of(bindings_.triggers(action), [&](const Trigger& trigger) {
        const bool down = model_ == EdgeModel::WA ? devices.slot_down(trigger.control) : devices.down(trigger.control);
        return down && !live(action, trigger.control);
    });
}

bool ActionReader::live(Action action, Control control) const {
    return contexts_.live(context_of(action), control, &bindings_);
}

bool ActionReader::usable(const Devices& devices, Action action, const Trigger& trigger) const {
    return live(action, trigger.control) && fits(trigger.shift, modifier_down(devices, Key::LEFT_SHIFT)) &&
           fits(trigger.ctrl, modifier_down(devices, Key::LEFT_CTRL)) &&
           fits(trigger.alt, modifier_down(devices, Key::LEFT_ALT));
}

bool ActionReader::test(Devices& devices, Action action, std::size_t index, Query query) {
    const Control control = bindings_.triggers(action)[index].control;

    if (model_ == EdgeModel::WA) {
        return test_wa(devices, control, query);
    }

    return test_per_action(devices, control, seen_[std::to_underlying(action)][index], query);
}

// WA.exe's test of a key and its latch, on the control's shared slot.
bool ActionReader::test_wa(Devices& devices, Control control, Query query) {
    if (query == Query::TAKEN) {
        return devices.latch(control) != Latch::NONE;
    }

    if (devices.latch(control) != Latch::NONE || !devices.slot_down(control)) {
        return false;
    }

    devices.set_latch(control, latch_for(query));
    return true;
}

bool ActionReader::test_per_action(const Devices& devices, Control control, Seen& seen, Query query) {
    if (!devices.down(control)) {
        return false;
    }

    const Seen now{.presses = devices.presses(control), .strokes = devices.strokes(control)};

    if (query == Query::HELD) {
        return true;
    }

    if (query == Query::TAKEN) {
        return seen.presses == now.presses;
    }

    // A repeating query wants a new stroke, the other a new press.
    if (query == Query::PRESSED ? seen.strokes == now.strokes : seen.presses == now.presses) {
        return false;
    }

    seen = now;
    return true;
}

bool ActionReader::first_trigger(Devices& devices, Action action, Query query) {
    const auto triggers = bindings_.triggers(action);
    for (std::size_t index = 0; index < triggers.size(); ++index) {
        if (usable(devices, action, triggers[index]) && test(devices, action, index, query)) {
            return true;
        }
    }

    return false;
}

// Ctrl+Home locks, Home unlocks; the lock answers otherwise.
bool ActionReader::control_locks(Devices& devices, Action action, Query query) {
    const auto index = std::to_underlying(action);
    const auto triggers = bindings_.triggers(action);
    if (triggers.empty() || !usable(devices, action, triggers.front()) || !test(devices, action, 0, query)) {
        return locks_.test(index);
    }

    const bool lock = modifier_down(devices, Key::LEFT_CTRL);

    // WA.exe latches the key ONCE, so its auto-repeat cannot unlock it.
    if (lock && model_ == EdgeModel::WA) {
        devices.set_latch(triggers.front().control, Latch::ONCE);
    }

    locks_.set(index, lock);
    return true;
}

// Shift+Esc, then both keys let go.
bool ActionReader::release_keys(Devices& devices, Action action, Query query) {
    const auto triggers = bindings_.triggers(action);
    if (triggers.empty() || !usable(devices, action, triggers.front()) || !test(devices, action, 0, query)) {
        return false;
    }

    const Trigger& trigger = triggers.front();
    devices.release_slot(trigger.control);

    if (trigger.shift == Modifier::DOWN) {
        devices.release_slot(Key::LEFT_SHIFT);
    }

    if (trigger.ctrl == Modifier::DOWN) {
        devices.release_slot(Key::LEFT_CTRL);
    }

    if (trigger.alt == Modifier::DOWN) {
        devices.release_slot(Key::LEFT_ALT);
    }

    return true;
}

// GetKeyState(VK_SCROLL) & 1, the lock key's light.
bool ActionReader::lock_light(const Devices& devices, Action action) const {
    const auto triggers = bindings_.triggers(action);
    if (triggers.empty() || !triggers.front().control.is_key() || !live(action, triggers.front().control)) {
        return false;
    }

    return devices.lock_on(triggers.front().control.key());
}

}  // namespace wh::controls
