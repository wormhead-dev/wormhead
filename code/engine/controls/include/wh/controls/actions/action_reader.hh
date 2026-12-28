// SPDX-License-Identifier: GPL-3.0-or-later
// Asking about actions: whether one is held, pressed, or its press taken,
// through a binding set, the live contexts and an edge model. WA.exe asks the
// same of its input state; in the WA model an answer can latch the control that
// gave it, so the order of queries matters there as it does in WA.exe.
#pragma once

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/binding_set.hh>
#include <wh/controls/actions/context_stack.hh>
#include <wh/controls/actions/edge_model.hh>
#include <wh/controls/actions/query.hh>
#include <wh/controls/devices/devices.hh>

#include <array>
#include <bitset>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace wh::controls {

class ActionReader {
public:
    explicit ActionReader(EdgeModel model, BindingSet bindings = {},
                          ContextStack contexts = ContextStack::everything());

    [[nodiscard]] EdgeModel model() const { return model_; }

    [[nodiscard]] const BindingSet& bindings() const { return bindings_; }

    // New bindings; the per-action edges start over.
    void set_bindings(BindingSet bindings);

    [[nodiscard]] const ContextStack& contexts() const { return contexts_; }

    [[nodiscard]] ContextStack& contexts() { return contexts_; }

    // The action's rule over its triggers that are live and whose modifiers are
    // right. An action outside the enumeration answers false.
    [[nodiscard]] bool query(Devices& devices, Action action, Query query);

    [[nodiscard]] bool held(Devices& devices, Action action) { return query(devices, action, Query::HELD); }

    [[nodiscard]] bool pressed(Devices& devices, Action action) { return query(devices, action, Query::PRESSED); }

    [[nodiscard]] bool pressed_once(Devices& devices, Action action) {
        return query(devices, action, Query::PRESSED_ONCE);
    }

    [[nodiscard]] bool taken(Devices& devices, Action action) { return query(devices, action, Query::TAKEN); }

    // A CONTROL_LOCKS action's lock (WA's Ctrl+Home).
    [[nodiscard]] bool locked(Action action) const;

    // Whether the action is physically held now, whatever latches the live
    // queries have taken: what recording samples as the player's held action.
    // A special rule is asked of a copy instead.
    [[nodiscard]] bool physical_held(const Devices& devices, Action action) const;

    // A control of the action is down while the action's context is not live
    // for it: the press is another context's, as a weapon panel's that takes
    // the Fire button to pick. An action with a special rule answers false.
    [[nodiscard]] bool control_taken(const Devices& devices, Action action) const;

private:
    struct Seen {
        std::uint32_t presses = 0;
        std::uint32_t strokes = 0;
    };

    // The action's context is live for the control, no context above it
    // capturing it (one capturing BOUND only the controls it binds).
    [[nodiscard]] bool live(Action action, Control control) const;
    [[nodiscard]] bool usable(const Devices& devices, Action action, const Trigger& trigger) const;
    [[nodiscard]] bool modifier_down(const Devices& devices, Key left) const;
    [[nodiscard]] bool test(Devices& devices, Action action, std::size_t index, Query query);
    [[nodiscard]] static bool test_wa(Devices& devices, Control control, Query query);
    [[nodiscard]] static bool test_per_action(const Devices& devices, Control control, Seen& seen, Query query);
    [[nodiscard]] bool first_trigger(Devices& devices, Action action, Query query);
    [[nodiscard]] bool control_locks(Devices& devices, Action action, Query query);
    [[nodiscard]] bool release_keys(Devices& devices, Action action, Query query);
    [[nodiscard]] bool lock_light(const Devices& devices, Action action) const;
    void reset_edges();

    EdgeModel model_;
    BindingSet bindings_;
    ContextStack contexts_;
    std::array<std::vector<Seen>, ACTION_COUNT> seen_{};
    std::bitset<ACTION_COUNT> locks_;
};

}  // namespace wh::controls
