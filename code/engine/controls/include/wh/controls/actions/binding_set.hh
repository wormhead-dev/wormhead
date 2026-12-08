// SPDX-License-Identifier: GPL-3.0-or-later
// Which triggers fire which action: an ordered list per action, any number of
// them, from any devices. Rebinding is replacing a list; a controller is more
// triggers in the same lists. profile/wa_bindings.hh builds WA.exe's own set,
// actions/bindings_text.hh reads and writes a set as text.
#pragma once

#include <wh/controls/actions/action.hh>
#include <wh/controls/actions/context.hh>
#include <wh/controls/actions/trigger.hh>

#include <array>
#include <span>
#include <vector>

namespace wh::controls {

class BindingSet {
public:
    // Every action unbound.
    BindingSet() = default;

    [[nodiscard]] std::span<const Trigger> triggers(Action action) const;
    // The action's triggers, in the order they are tested.
    void bind(Action action, std::vector<Trigger> triggers);
    // One more trigger, tested after the others.
    void add(Action action, const Trigger& trigger);
    // An action of `context` has a trigger on `control`, or on a control
    // sharing its slot (Devices::slot: the keypad's Enter is Return's).
    [[nodiscard]] bool binds(Context context, Control control) const;

    friend bool operator==(const BindingSet&, const BindingSet&) = default;

private:
    std::array<std::vector<Trigger>, ACTION_COUNT> triggers_{};
};

}  // namespace wh::controls
